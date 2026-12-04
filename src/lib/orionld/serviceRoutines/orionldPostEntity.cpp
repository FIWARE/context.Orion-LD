/*
*
* Copyright 2022 FIWARE Foundation e.V.
*
* This file is part of Orion-LD Context Broker.
*
* Orion-LD Context Broker is free software: you can redistribute it and/or
* modify it under the terms of the GNU Affero General Public License as
* published by the Free Software Foundation, either version 3 of the
* License, or (at your option) any later version.
*
* Orion-LD Context Broker is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero
* General Public License for more details.
*
* You should have received a copy of the GNU Affero General Public License
* along with Orion-LD Context Broker. If not, see http://www.gnu.org/licenses/.
*
* For those usages not covered by this license please contact with
* orionld at fiware dot org
*
* Author: Ken Zangelin
*/
#include <string.h>                                              // strcmp

extern "C"
{
#include "ktrace/kTrace.h"                                       // KT_*
#include "kjson/KjNode.h"                                        // KjNode
#include "kjson/kjLookup.h"                                      // kjLookup
#include "kjson/kjBuilder.h"                                     // kjChildRemove, kjChildAdd, kjArray, ...
#include "kjson/kjClone.h"                                       // kjClone
}

#include "orionld/types/OrionldContextItem.h"                    // OrionldContextItem
#include "orionld/common/orionldState.h"                         // orionldState
#include "orionld/common/orionldError.h"                         // orionldError
#include "orionld/common/traceLevels.h"                          // KTrace levels
#include "orionld/common/dotForEq.h"                             // dotForEq
#include "orionld/common/responseFix.h"                          // responseFix
#include "orionld/kjTree/kjTreeLog.h"                            // KT_TREE
#include "orionld/payloadCheck/PCHECK.h"                         // PCHECK_OBJECT, PCHECK_EMPTY_OBJECT, ...
#include "orionld/payloadCheck/pCheckEntity.h"                   // pCheckEntity
#include "orionld/legacyDriver/legacyPostEntity.h"               // legacyPostEntity
#include "orionld/dbModel/dbModelFromApiAttribute.h"             // dbModelFromApiAttribute
#include "orionld/dbModel/dbModelToApiEntity.h"                  // dbModelToApiEntity
#include "orionld/mongoc/mongocEntityLookup.h"                   // mongocEntityLookup
#include "orionld/mongoc/mongocAttributesAdd.h"                  // mongocAttributesAdd
#include "orionld/notifications/alteration.h"                    // alteration
#include "orionld/notifications/previousValues.h"                // previousValues
#include "orionld/notifications/sysAttrsStrip.h"                 // sysAttrsStrip
#include "orionld/distOp/distOpRequests.h"                       // distOpRequests
#include "orionld/distOp/distOpResponses.h"                      // distOpResponses
#include "orionld/distOp/distOpListRelease.h"                    // distOpListRelease
#include "orionld/distOp/distOpSuccess.h"                        // distOpSuccess
#include "orionld/distOp/distOpFailure.h"                        // distOpFailure
#include "orionld/dds/ddsPublishAttribute.h"                     // ddsPublishAttribute
#include "orionld/serviceRoutines/orionldPostEntity.h"           // Own Interface



// -----------------------------------------------------------------------------
//
// dbEntityTypeExtract -
//
KjNode* dbEntityTypeExtract(KjNode* dbEntityP)
{
  KjNode* _idP = kjLookup(dbEntityP, "_id");

  if (_idP != NULL)
    return kjLookup(_idP, "type");

  return NULL;
}



// ----------------------------------------------------------------------------
//
// attributeToDbArray -
//
static bool attributeToDbArray(KjNode* dbAttrArray, KjNode* apiAttributeP, KjNode* dbAttrsP, KjNode* attrsAddedV, bool* ignoreP)
{
  // MUST CLONE as dbModelFromApiAttribute is DESTRUCTIVE + Need copy for dbAttrArray
  KjNode* dbAttributeP = kjClone(orionldState.kjsonP, apiAttributeP);

  if (dbModelFromApiAttribute(dbAttributeP, dbAttrsP, attrsAddedV, NULL, ignoreP, true, NULL) == true)  // FIXME: Need the pointer to the @datasets DB field
  {
    // Change name from .names to mdNames
    KjNode* mdNamesP = kjLookup(dbAttributeP, ".names");
    if (mdNamesP != NULL)
      mdNamesP->name = (char*) "mdNames";

    kjChildAdd(dbAttrArray, dbAttributeP);
    return true;
  }

  return false;
}



// ----------------------------------------------------------------------------
//
// dbAttrsMerge -
//
static void dbAttrsMerge(KjNode* dbAttrsP, KjNode* dbAttrsUpdate, bool replace)
{
  KjNode* newAttrP = dbAttrsUpdate->value.firstChildP;
  KjNode* next;

  while (newAttrP != NULL)
  {
    KT_T(KtSR, "Incoming attribute '%s'", newAttrP->name);

    next = newAttrP->next;

    kjChildRemove(dbAttrsUpdate, newAttrP);

    KjNode* oldAttrP = kjLookup(dbAttrsP, newAttrP->name);

    if (oldAttrP != NULL)
    {
      // Either REPLACE or IGNORE
      if (replace == true)
        kjChildRemove(dbAttrsP, oldAttrP);
      else
      {
        newAttrP = next;
        continue;
      }
    }

    kjChildAdd(dbAttrsP, newAttrP);

    newAttrP = next;
  }
}



// ----------------------------------------------------------------------------
//
// orionldPostEntity -
//
bool orionldPostEntity(void)
{
  if ((experimental == false) || (orionldState.in.legacy != NULL))                      // If Legacy header - use old implementation
    return legacyPostEntity();

  char* entityId                  = orionldState.wildcard[0];
  char* entityType                = orionldState.uriParams.type;
  bool  ignoreExistingAttributes  = (orionldState.uriParamOptions.noOverwrite == true)? true : false;

  PCHECK_OBJECT(orionldState.requestTree, 0, NULL, "Entity Fragment", 400);
  PCHECK_OBJECT_EMPTY(orionldState.requestTree, 0, NULL, "Entity Fragment", 400);
  PCHECK_URI(entityId, true, 0, NULL, "Entity::id in URL", 400);

  //
  // Get the entity from the database
  //
  KjNode* dbEntityP = mongocEntityLookup(entityId, entityType, NULL, NULL, NULL);
  if (dbEntityP == NULL)
  {
    if (orionldState.distributed == false)
    {
      orionldError(OrionldResourceNotFound, "Entity does not exist", entityId, 404);
      return false;
    }
    else
      KT_T(KtSR, "Entity '%s' does not exist, but must alsdo check registrations", entityId);
  }
  else
    KT_T(KtSR, "The entity '%s' was found in the local DB", entityId);

  // Keep untouched initial state of the entity in the database - for alterations (to check for false updates)
  KjNode* initialDbEntityP = NULL;  // kjClone(orionldState.kjsonP, dbEntityP);
  KjNode* dbAttrsP         = (dbEntityP != NULL)? kjLookup(dbEntityP, "attrs") : NULL;

  // Save a snapshot of the DB attributes before they get modified.
  // troePostEntity uses this to determine per-attribute opMode (Replace vs Append).
  if (dbAttrsP != NULL)
    orionldState.patchBase = kjClone(orionldState.kjsonP, dbAttrsP);

  //
  // Check the Entity, expand averything and transform it into Normalized form
  //
  // Actually, no, let's use pCheckAttribute on every individual attribute instead
  //
  if (pCheckEntity(orionldState.requestTree, false, dbAttrsP) == false)
    return false;

  previousValues(orionldState.requestTree, dbAttrsP);

  //
  // We need the Entity Type for ALTERATIONS - match subscriptions
  // For that we need to go to the database..
  // While the Entity Type is optional in the payload body, we can't trust that - the truth is in the DB
  //
  // If entity type is present in the payload body, it must be a String and identical to the entity type in the database
  //
  KjNode* dbTypeNodeP = (dbEntityP != NULL)? dbEntityTypeExtract(dbEntityP) : NULL;
  entityType = (dbTypeNodeP != NULL)? dbTypeNodeP->value.s : entityType;
  orionldState.entityTypeForTroe = entityType;

  //
  // If the Entity ID or Type is present in the payload body, validate against the target entity and strip before processing attributes
  //
  KjNode* payloadIdP = kjLookup(orionldState.requestTree, "id");
  if (payloadIdP != NULL)
  {
    if (strcmp(payloadIdP->value.s, entityId) != 0)
    {
      orionldError(OrionldBadRequestData, "Non-matching entity id in payload body", payloadIdP->value.s, 400);
      return false;
    }
    kjChildRemove(orionldState.requestTree, payloadIdP);
  }

  KjNode* payloadTypeP = kjLookup(orionldState.requestTree, "type");
  if (payloadTypeP != NULL)
  {
    if ((entityType != NULL) && (strcmp(payloadTypeP->value.s, entityType) != 0))
    {
      orionldError(OrionldBadRequestData, "Mismatching Entity::type in payload body", "Does not coincide with the Entity::type in the database", 400);
      return false;
    }
    kjChildRemove(orionldState.requestTree, payloadTypeP);
  }

  //
  // If the Entity Type is present in the payload body ... need to make sure it's a match
  //
  if (orionldState.payloadTypeNode != NULL)
  {
    if ((entityType != NULL) && (strcmp(orionldState.payloadTypeNode->value.s, entityType) != 0))
    {
      orionldError(OrionldBadRequestData, "Mismatching Entity::type in payload body", "Does not coincide with the Entity::type in the database", 400);
      return false;
    }
  }

  //
  // POST /entities/{entityId}/attrs does not implement datasetId instances. Letting one through
  // writes an EMPTY attribute over the stored default instance (attributeToDbArray has no access
  // to the entity's @datasets), and the emptied entity then fails to convert back to API format -
  // the broker crashed on it. Rejected up front with 501, BEFORE anything is forwarded or written.
  // Same stance as PATCH /entities/{entityId}/attrs.
  //
  if (orionldState.requestTree != NULL)
  {
    for (KjNode* attrP = orionldState.requestTree->value.firstChildP; attrP != NULL; attrP = attrP->next)
    {
      if ((attrP->type == KjArray) || ((attrP->type == KjObject) && (kjLookup(attrP, "datasetId") != NULL)))
      {
        orionldError(OrionldOperationNotSupported,
                     "Not Implemented",
                     "datasetId instances are not supported by POST /entities/{entityId}/attrs",
                     501);
        return false;
      }
    }
  }

  KjNode*  treeForTroe = NULL;
  DistOp*  distOpList  = NULL;

  if (orionldState.distributed == true)
    distOpList = distOpRequests(entityId, entityType, DoAppendAttrs, orionldState.requestTree);

  if ((distOpList == NULL) && (dbEntityP == NULL))
  {
    orionldError(OrionldResourceNotFound, "Entity does not exist", entityId, 404);
    return false;
  }

  KjNode* responseBody = kjObject(orionldState.kjsonP, NULL);
  KjNode* attrExists   = kjObject(orionldState.kjsonP, NULL);

  if (orionldState.requestTree != NULL)
  {
    // Remove scope if present
    KjNode* scopeP = kjLookup(orionldState.requestTree, "scope");
    if (scopeP != NULL)
      kjChildRemove(orionldState.requestTree, scopeP);

    //
    // Loop over the incoming payload tree
    // Foreach attribute
    // - lookup in DB
    // - if present in DB:
    //   - if IGNORE:
    //     - Add to 'success' (steal from legacyPostEntity)
    //     - REMOVE from orionldState.requestTree (for TRoE and ALTERATION)
    //   - if REPLACE:
    //     - add to dbNewAttrV
    //     - Add to 'successs' (steal from legacyPostEntity)
    // - if not present in DB
    //   - add to dbNewAttrV
    //
    // - Write to DB - just a bunch of $set in attrs (and $push? to attrNames)
    // - Merge dbEntityP with dbNewAttrV => finalDbEntityP that is needed for ALTERATIONS
    //
    KjNode* newDbAttrNamesV = kjArray(orionldState.kjsonP, NULL);
    KjNode* dbAttrsUpdate   = kjObject(orionldState.kjsonP, NULL);
    KjNode* attrP           = orionldState.requestTree->value.firstChildP;
    KjNode* next;

    while (attrP)
    {
      next = attrP->next;

      // The attribute name was expanded by pcheckEntity - now we can check whether it already exists locally
      char eqName[512];
      strncpy(eqName, attrP->name, sizeof(eqName) - 1);
      dotForEq(eqName);
      KjNode* dbAttrP = (dbAttrsP != NULL)? kjLookup(dbAttrsP, eqName) : NULL;

      if (dbAttrP != NULL)
      {
        if (ignoreExistingAttributes == true)
        {
          // Move attribute to 'attrExists' for later call to distOpFailure
          kjChildRemove(orionldState.requestTree, attrP);
          kjChildAdd(attrExists, attrP);
        }
        else
        {
          bool ignore = false;
          if (attributeToDbArray(dbAttrsUpdate, attrP, dbAttrsP, newDbAttrNamesV, &ignore) == false)
          {
            distOpFailure(responseBody, NULL, orionldState.pd.title, orionldState.pd.detail, 400, attrP->name);
            kjChildRemove(orionldState.requestTree, attrP);
          }
          else
            distOpSuccess(responseBody, NULL, entityId, attrP->name);
        }
      }
      else
      {
        bool ignore = false;
        if (attributeToDbArray(dbAttrsUpdate, attrP, dbAttrsP, newDbAttrNamesV, &ignore) == false)
        {
          distOpFailure(responseBody, NULL, orionldState.pd.title, orionldState.pd.detail, 400, attrP->name);
          kjChildRemove(orionldState.requestTree, attrP);
        }
        else
          distOpSuccess(responseBody, NULL, entityId, attrP->name);
      }

      attrP = next;
    }

    if (dbAttrsUpdate->value.firstChildP != NULL)
    {
      if (mongocAttributesAdd(entityId, newDbAttrNamesV, dbAttrsUpdate, false) == false)
      {
        orionldError(OrionldInternalError, "Database Error", "mongocAttributesAdd failed", 500);
        return false;
      }

      // WARNING: dbAttrsMerge DESTROYS dbEntityP - the initial state of the entity ...
      // Seems like it also destroys the incoming requestTree, so, need to clone for TRoE
      // Would be nice to have it NOT destroying the incoming tree (modified by pCheckAttribute)
      //
      if (troe)
        treeForTroe = kjClone(orionldState.kjsonP, orionldState.requestTree);

      if (dbAttrsP != NULL)
      {
        KT_TREE(dbEntityP, "DB Entity before merge", KtSR);
        dbAttrsMerge(dbAttrsP, dbAttrsUpdate, orionldState.uriParamOptions.noOverwrite == false);
        KT_TREE(dbEntityP, "DB Entity after merge", KtSR);

        OrionldProblemDetails  pd;
        KjNode*                finalApiEntityWithSysAttrs = dbModelToApiEntity2(dbEntityP, true, RF_NORMALIZED, orionldState.uriParams.lang, false, &pd);

        if (finalApiEntityWithSysAttrs == NULL)  // kjClone(NULL) crashes - and there is nothing to notify from
        {
          KT_E("Internal Error (unable to convert the updated entity '%s' to API format: %s: %s)", entityId, pd.title, pd.detail);
          orionldError(OrionldInternalError, "Internal Error", "unable to convert the updated entity to API format", 500);
          return false;
        }

        KjNode*                finalApiEntity             = kjClone(orionldState.kjsonP, finalApiEntityWithSysAttrs);
        sysAttrsStrip(finalApiEntity);

        OrionldAlteration*     alterationP                = alteration(entityId, entityType, finalApiEntity, orionldState.requestTree, initialDbEntityP);
        alterationP->finalApiEntityWithSysAttrsP = finalApiEntityWithSysAttrs;
      }
    }
  }

  //
  // We publish on DDS if 'ddsSupport' is on.
  // BUT, we don't publish if the info comes from DDS, obviously!
  //
  if ((ddsSupport == true) && (orionldState.ddsSample == false))
  {
    // Only publish those attributes that have been modified
    for (KjNode* attrP = orionldState.alterations->finalApiEntityP->value.firstChildP; attrP != NULL; attrP = attrP->next)
    {
      if (strcmp(attrP->name, "id")   == 0) continue;
      if (strcmp(attrP->name, "type") == 0) continue;

      if (kjLookup(orionldState.requestTree, attrP->name) != NULL)
        ddsPublishAttribute(orionldState.alterations->entityId, attrP->name, attrP, false);
    }
  }

  if (attrExists->value.firstChildP != NULL)
  {
    DistOp local;
    bzero(&local, sizeof(local));
    local.requestBody = attrExists;

    distOpFailure(responseBody, &local, "attribute already exists", "overwrite is not allowed", 400, NULL);
  }

  if (distOpList != NULL)
    distOpResponses(distOpList, responseBody);

  responseFix(responseBody, DoAppendAttrs, 204, entityId);

  if (orionldState.curlDoMultiP != NULL)
    distOpListRelease(distOpList);

  if (troe)
    orionldState.requestTree = treeForTroe;

  // The orionldState.requestTree is OK for TRoE - as ignored attributes have been removed
  return true;
}
