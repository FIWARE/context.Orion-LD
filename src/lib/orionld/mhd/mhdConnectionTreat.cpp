/*
*
* Copyright 2018 FIWARE Foundation e.V.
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
#include <string.h>                                                // strncpy
#include <semaphore.h>                                             // sem_wait, sem_post

extern "C"
{
#include "kbase/kMacros.h"                                         // K_FT
#include "kbase/kTime.h"                                           // kTimeGet
#include "kbase/kStringSplit.h"                                    // kStringSplit
#include "ktrace/kTrace.h"                                         // KT_*
#include "kalloc/kaStrdup.h"                                       // kaStrdup
#include "kjson/KjNode.h"                                          // KjNode
#include "kjson/kjBufferCreate.h"                                  // kjBufferCreate
#include "kjson/kjParse.h"                                         // kjParse
#include "kjson/kjRenderSize.h"                                    // kjRenderSize, kjFastRenderSize
#include "kjson/kjRender.h"                                        // kjRender, kjFastRender
#include "kjson/kjClone.h"                                         // kjClone
#include "kjson/kjFree.h"                                          // kjFree
#include "kjson/kjBuilder.h"                                       // kjString, ...
#include "kjson/kjLookup.h"                                        // kjLookup
#include "kjson/kjNodeDecouple.h"                                  // kjNodeDecouple
#include "kprom/kprom.h"                                           // kpromCounterInc
}

#include "orionld/types/OrionldResponseErrorType.h"                // orionldResponseErrorType
#include "orionld/types/OrionldProblemDetails.h"                   // OrionldProblemDetails, pdTreeCreate
#include "orionld/types/OrionldGeoIndex.h"                         // OrionldGeoIndex
#include "orionld/types/OrionLdRestService.h"                      // ORIONLD_URIPARAM_LIMIT, ...
#include "orionld/types/OrionldHeader.h"                           // orionldHeaderAdd
#include "orionld/common/orionldState.h"                           // orionldState, orionldHostName, coreContextUrl
#include "orionld/common/orionldError.h"                           // orionldError
#include "orionld/common/traceLevels.h"                            // KTrace levels
#include "orionld/common/SCOMPARE.h"                               // SCOMPARE
#include "orionld/common/CHECK.h"                                  // CHECK
#include "orionld/common/uuidGenerate.h"                           // uuidGenerate
#include "orionld/common/dotForEq.h"                               // dotForEq
#include "orionld/common/orionldTenantCreate.h"                    // orionldTenantCreate
#include "orionld/common/orionldTenantGet.h"                       // orionldTenantGet
#include "orionld/common/numberToDate.h"                           // numberToDate
#include "orionld/common/performance.h"                            // PERFORMANCE
#include "orionld/common/tenantList.h"                             // tenant0
#include "orionld/http/httpHeaderLinkAdd.h"                        // httpHeaderLinkAdd
#include "orionld/mongoc/mongocTenantExists.h"                     // mongocTenantExists
#include "orionld/mongoc/mongocGeoIndexCreate.h"                   // mongocGeoIndexCreate
#include "orionld/mongoCppLegacy/mongoCppLegacyGeoIndexCreate.h"   // mongoCppLegacyGeoIndexCreate
#include "orionld/db/dbGeoIndexLookup.h"                           // dbGeoIndexLookup
#include "orionld/payloadCheck/pcheckName.h"                       // pcheckName
#include "orionld/context/orionldCoreContext.h"                    // orionldCoreContextP
#include "orionld/context/orionldContextFromUrl.h"                 // orionldContextFromUrl
#include "orionld/context/orionldContextFromTree.h"                // orionldContextFromTree
#include "orionld/context/orionldContextUrlGenerate.h"             // orionldContextUrlGenerate
#include "orionld/context/orionldContextItemExpand.h"              // orionldContextItemExpand
#include "orionld/context/orionldAttributeExpand.h"                // orionldAttributeExpand
#include "orionld/context/orionldContextSimplify.h"                // orionldContextSimplify
#include "orionld/contextCache/orionldContextCachePersist.h"       // orionldContextCachePersist
#include "orionld/serviceRoutines/orionldPatchAttribute.h"         // orionldPatchAttribute
#include "orionld/serviceRoutines/orionldGetEntity.h"              // orionldGetEntity
#include "orionld/serviceRoutines/orionldGetEntities.h"            // orionldGetEntities
#include "orionld/serviceRoutines/orionldPostEntities.h"           // orionldPostEntities
#include "orionld/serviceRoutines/orionldPostSubscriptions.h"      // orionldPostSubscriptions
#include "orionld/serviceRoutines/orionldPatchSubscription.h"      // orionldPatchSubscription
#include "orionld/serviceRoutines/orionldGetMetrics.h"             // orionldGetMetrics
#include "orionld/mhd/mhdReply.h"                                  // mhdReply
#include "orionld/mhd/mhdConnectionTreat.h"                        // Own Interface



// -----------------------------------------------------------------------------
//
// uriParamName -
//
static const char* uriParamName(uint64_t bit)
{
  switch (bit)
  {
  case ORIONLD_URIPARAM_LIMIT:               return "limit";
  case ORIONLD_URIPARAM_OFFSET:              return "offset";
  case ORIONLD_URIPARAM_IDLIST:              return "id";
  case ORIONLD_URIPARAM_TYPELIST:            return "type";
  case ORIONLD_URIPARAM_IDPATTERN:           return "idPattern";
  case ORIONLD_URIPARAM_ATTRS:               return "attrs";
  case ORIONLD_URIPARAM_Q:                   return "q";
  case ORIONLD_URIPARAM_GEOREL:              return "georel";
  case ORIONLD_URIPARAM_GEOMETRY:            return "geometry";
  case ORIONLD_URIPARAM_COORDINATES:         return "coordinates";
  case ORIONLD_URIPARAM_GEOPROPERTY:         return "geoproperty";
  case ORIONLD_URIPARAM_GEOMETRYPROPERTY:    return "geometryProperty";
  case ORIONLD_URIPARAM_CSF:                 return "csf";
  case ORIONLD_URIPARAM_OPTIONS:             return "options";
  case ORIONLD_URIPARAM_COUNT:               return "count";
  case ORIONLD_URIPARAM_DATASETID:           return "datasetId";
  case ORIONLD_URIPARAM_DELETEALL:           return "deleteAll";
  case ORIONLD_URIPARAM_TIMEPROPERTY:        return "timeproperty";
  case ORIONLD_URIPARAM_TIMEREL:             return "timerel";
  case ORIONLD_URIPARAM_TIMEAT:              return "timeAt";
  case ORIONLD_URIPARAM_ENDTIMEAT:           return "endTimeAt";
  case ORIONLD_URIPARAM_DETAILS:             return "details";
  case ORIONLD_URIPARAM_PRETTYPRINT:         return "prettyPrint";
  case ORIONLD_URIPARAM_SPACES:              return "spaces";
  case ORIONLD_URIPARAM_SUBSCRIPTION_ID:     return "subscriptionId";
  case ORIONLD_URIPARAM_LOCATION:            return "location";
  case ORIONLD_URIPARAM_LASTN:              return "lastN";
  case ORIONLD_URIPARAM_URL:                 return "url";
  case ORIONLD_URIPARAM_RELOAD:              return "reload";
  case ORIONLD_URIPARAM_NOTEXISTS:           return "notExists";
  case ORIONLD_URIPARAM_RELATIONSHIPS:       return "relationships";
  case ORIONLD_URIPARAM_GEOPROPERTIES:       return "geoProperties";
  case ORIONLD_URIPARAM_LANGUAGEPROPERTIES:  return "languageProperties";
  case ORIONLD_URIPARAM_OBSERVEDAT:          return "observedAt";
  case ORIONLD_URIPARAM_LANG:                return "lang";
  case ORIONLD_URIPARAM_LOCAL:               return "local";
  case ORIONLD_URIPARAM_RESET:               return "reset";
  case ORIONLD_URIPARAM_LEVEL:               return "level";
  case ORIONLD_URIPARAM_ENTITYMAP:           return "entityMap";
  case ORIONLD_URIPARAM_FORMAT:              return "format";
  case ORIONLD_URIPARAM_EXPAND_VALUES:       return "expandValues";
  case ORIONLD_URIPARAM_KIND:                return "kind";
  case ORIONLD_URIPARAM_ORDERBY:             return "orderBy";
  case ORIONLD_URIPARAM_REVERSE:             return "reverse";
  case ORIONLD_URIPARAM_PICK:                return "pick";
  case ORIONLD_URIPARAM_DATASETID_LIST:      return "datasetId (as list)";
  case ORIONLD_URIPARAM_DDSSYNC:             return "ddsSync";
  case ORIONLD_URIPARAM_SPLITENTITIES:       return "splitEntities";
  // FIXME: Add missing constants!
  }

  return "unknown URI parameter";
}



// -----------------------------------------------------------------------------
//
// contentTypeCheck -
//
// - Content-Type: application/json + no context at all - OK
// - Content-Type: application/json + context in payload - see error
// - Content-Type: application/json + context in HTTP Header - OK
// - Content-Type: application/ld+json + no context at all - see error
// - Content-Type: application/ld+json + context in payload - OK
// - Content-Type: application/ld+json + context in HTTP Header - see error
// - Content-Type: application/ld+json + context in HTTP Header + context in payload - see error
//
// NOTE
//   For this function to work properly, the payload must have been parsed, so that we know whether there is
//   a "@context" member as part of the payload or not.
//
static bool contentTypeCheck(void)
{
  if ((orionldState.verb != HTTP_POST) && (orionldState.verb != HTTP_PATCH))
    return true;

  if (orionldState.requestTree == NULL)
    return true;  // No error detected about Content-Type, error postponed to later check

  if (orionldState.requestTree->type != KjObject)  // FIXME: Are all payloads JSON Objects ... ?
    return true;  // No error detected about Content-Type, error postponed to later check


  //
  // Checking that Content-Type is consistent with how context is added
  // - application/ld+json:
  //     @context MUST be in payload
  //     HTTP Link header cannot be present
  // - application/json:
  //     @context cannot be in payload
  //     HTTP Link header may or not be present
  //
  char* errorTitle           = NULL;
  char* errorDetails         = NULL;

  if (orionldState.in.contentType == MT_JSONLD)
  {
    if (orionldState.linkHttpHeaderPresent == true)
    {
      errorTitle   = (char*) "@context in Link HTTP Header";
      errorDetails = (char*) "For application/ld+json, the @context must come inside the JSON payload, NOT in HTTP Header";
    }

    if (orionldState.payloadContextNode == NULL)
    {
      errorTitle   = (char*) "@context missing in JSON payload";
      errorDetails = (char*) "For application/ld+json, the @context must be present in the JSON payload";
    }
  }
  else
  {
    if (orionldState.payloadContextNode != NULL)
    {
      errorTitle   = (char*) "Mismatch between /Content-Type/ and contents of the request payload body";
      errorDetails = (char*) "Content-Type is application/json, yet a '@context' item was present in the payload body";
    }
  }

  if (errorTitle != NULL)
  {
    KT_W("Bad Input (%s: %s)", errorTitle, errorDetails);

    orionldError(OrionldBadRequestData, errorTitle, errorDetails, 400);
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// payloadEmptyCheck -
//
static bool payloadEmptyCheck(void)
{
  // No payload?
  if (orionldState.in.payload == NULL)
  {
    orionldError(OrionldBadRequestData, "payload missing", NULL, 400);
    return false;
  }

  // Empty payload?
  if (orionldState.in.payload[0] == 0)
  {
    orionldError(OrionldBadRequestData, "payload missing", NULL, 400);
    return false;
  }

  return true;
}






// -----------------------------------------------------------------------------
//
// payloadParseAndExtractSpecialFields -
//
static bool payloadParseAndExtractSpecialFields(bool* contextToBeCashedP)
{
  //
  // Parse the payload
  //
  PERFORMANCE(parseStart);
  orionldState.requestTree = kjParse(orionldState.kjsonP, orionldState.in.payload);
  PERFORMANCE(parseEnd);

  //
  // Parse Error?
  //
  if (orionldState.requestTree == NULL)
  {
    orionldError(OrionldInvalidRequest, "JSON Parse Error", "Invalid JSON payload", 400);
    return false;
  }

  //
  // All requests are either arrays or objects
  //
  if ((orionldState.requestTree->type != KjArray) && (orionldState.requestTree->type != KjObject))
  {
    orionldError(OrionldBadRequestData, "Invalid Payload", "The payload data must be either a JSON Array or a JSON Object", 400);
    return false;
  }

  //
  // Empty payload object?  ("{}" resulting in a tree with one Object that has no children)
  //
  if ((orionldState.requestTree->type == KjObject) && (orionldState.requestTree->value.firstChildP == NULL))
  {
    orionldError(OrionldBadRequestData, "Invalid Payload Body", "Empty Object", 400);
    return false;
  }

  //
  // Empty payload array?  ("[]" resulting in a tree with one Object that has no children)
  //
  if ((orionldState.requestTree->type == KjArray) && (orionldState.requestTree->value.firstChildP == NULL))
  {
    orionldError(OrionldBadRequestData, "Invalid Payload Body", "Empty Array", 400);
    return false;
  }

  //
  // Looking up "@context" attribute at first level in payload
  // Checking also for duplicates.
  //
  // If ORIONLD_SERVICE_OPTION_PREFETCH_ENTITY_ID is set in Service Options, also look up entity::id,type
  //
  bool idAndType = ((orionldState.serviceP != NULL) && (orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_PREFETCH_ID_AND_TYPE));

  if (idAndType)
  {
    KjNode* prev      = NULL;
    KjNode* attrNodeP = orionldState.requestTree->value.firstChildP;

    // kjTreeFirstLevelPresent("Before Removing", orionldState.requestTree);
    while (attrNodeP != NULL)
    {
      if (attrNodeP->name == NULL)
      {
        attrNodeP = attrNodeP->next;
        continue;
      }

      if (SCOMPARE9(attrNodeP->name, '@', 'c', 'o', 'n', 't', 'e', 'x', 't', 0))
      {
        if (orionldState.payloadContextNode != NULL)
        {
          KT_W("Bad Input (duplicated attribute: '@context'");
          orionldError(OrionldBadRequestData, "Duplicated field", "@context", 400);
          return false;
        }

        orionldState.payloadContextNode = attrNodeP;
        KT_T(KtContextInBody, "Found an @contest in the payload body - removing it and keeping it in orionldState.payloadContextNode");
        KT_TREE(orionldState.payloadContextNode, "@context in body", KtContextInBody);

        attrNodeP = orionldState.payloadContextNode->next;
        kjNodeDecouple(orionldState.requestTree, orionldState.payloadContextNode, prev);
      }
      else if (SCOMPARE3(attrNodeP->name, 'i', 'd', 0) || SCOMPARE4(attrNodeP->name, '@', 'i', 'd', 0))
      {
        if (orionldState.payloadIdNode != NULL)
        {
          KT_W("Bad Input (duplicated attribute: 'id'");
          orionldError(OrionldBadRequestData, "Duplicated field", "id", 400);
          return false;
        }

        attrNodeP->name = (char*) "id";
        STRING_CHECK(attrNodeP, "id");
        URI_CHECK(attrNodeP->value.s, "id", true);

        orionldState.payloadIdNode = attrNodeP;
        attrNodeP                  = attrNodeP->next;
        kjNodeDecouple(orionldState.requestTree, orionldState.payloadIdNode, prev);
      }
      else if (SCOMPARE5(attrNodeP->name, 't', 'y', 'p', 'e', 0) || SCOMPARE6(attrNodeP->name, '@', 't', 'y', 'p', 'e', 0))
      {
        if (orionldState.payloadTypeNode != NULL)
        {
          KT_W("Bad Input (duplicated attribute: 'type'");
          orionldError(OrionldBadRequestData, "Duplicated field", "type", 400);
          return false;
        }

        attrNodeP->name = (char*) "type";
        STRING_CHECK(attrNodeP, "type");
        URI_CHECK(attrNodeP->value.s, "type", false);

        orionldState.payloadTypeNode = attrNodeP;
        attrNodeP                    = attrNodeP->next;
        kjNodeDecouple(orionldState.requestTree, orionldState.payloadTypeNode, prev);
      }
      else
      {
        prev      = attrNodeP;
        attrNodeP = attrNodeP->next;
      }
    }
  }
  else
  {
    KjNode* prev = NULL;

    if (orionldState.requestTree->type == KjObject)
    {
      for (KjNode* attrNodeP = orionldState.requestTree->value.firstChildP; attrNodeP != NULL; attrNodeP = attrNodeP->next)
      {
        if (attrNodeP->name == NULL)
          continue;

        if (SCOMPARE9(attrNodeP->name, '@', 'c', 'o', 'n', 't', 'e', 'x', 't', 0))
        {
          if (orionldState.payloadContextNode != NULL)
          {
            KT_W("Bad Input (duplicated attribute: '@context'");
            orionldError(OrionldBadRequestData, "Duplicated field", "@context", 400);
            return false;
          }

          orionldState.payloadContextNode = attrNodeP;

          kjNodeDecouple(orionldState.requestTree, orionldState.payloadContextNode, prev);
        }

        prev = attrNodeP;
      }
    }
  }

  if (orionldState.payloadContextNode != NULL)
  {
    KjNode* cNodeP = orionldState.payloadContextNode;
    // A @context in the payload must be a JSON String, Array, or an Object
    if ((cNodeP->type != KjString) && (cNodeP->type != KjArray) && (cNodeP->type != KjObject))
    {
      orionldError(OrionldBadRequestData, "Not a JSON Array nor Object nor a String", "@context", 400);
      return false;
    }

    if ((cNodeP->type == KjArray) && (cNodeP->value.firstChildP == NULL))
    {
      orionldError(OrionldBadRequestData, "Empty JSON Array", "@context", 400);
      return false;
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// pCheckLinkHeader -
//
// ToDo:
//   A link header can be a comma-separated list of various things.
// E.g.:
// <https://context/ngsi-ld.jsonld>; rel="http://www.w3.org/ns/json-ld#context"; type="application/ld+json", </entities?q=temperature==100&limit=3&offset=1>; rel="prev", </entities?q=temperature==100&limit=3&offset=7>; rel="next"
//
// So, I'll need to parse this, and turn it into an array opc char* of 3 elements (for the example above)
// Then, find the "rel" element inside the strings and finally treat it as an @context if rel == "http://www.w3.org/ns/json-ld#context"
//
char* pCheckLinkHeader(char* link)
{
  KT_T(KtLinkHeader, "link: '%s'", link);
  if (link[0] != '<')
  {
    orionldError(OrionldBadRequestData, "invalid Link HTTP header", "link doesn't start with '<'", 400);
    return NULL;
  }

  char* linkStart = &link[1];  // Step over initial '<'
  char* cP        = linkStart;

  while (*cP != '>')
  {
    if (*cP == 0)
    {
      orionldError(OrionldBadRequestData, "Invalid Link HTTP Header", "missing '>' at end of URL of link", 400);
      return NULL;
    }

    ++cP;
  }

  *cP = 0;  // End of string for the URL

  if (pCheckUri(linkStart, "Link", true) == false)
    KT_RE(NULL, "pCheckUri failed");

  KT_T(KtLinkHeader, "link: '%s'", linkStart);
  return linkStart;
}



// -----------------------------------------------------------------------------
//
// coreContextToResponse -
//
static void coreContextToResponse(KjNode* responseP)
{
  if (responseP->type == KjObject)
  {
    KjNode* contextP = kjLookup(responseP, "@context");

    if (contextP != NULL)
    {
      if (contextP->type == KjString)
      {
        //
        // If the string is the core context, all OK
        // If not, we have to creat an array of the user context and the core context
        //
        if (strcmp(contextP->value.s, coreContextUrl) != 0)
        {
          KjNode* userContext      = kjString(orionldState.kjsonP, NULL, contextP->value.s);
          KjNode* coreContextNodeP = kjString(orionldState.kjsonP, NULL, coreContextUrl);

          //
          // Change contextP from String to Array
          //
          contextP->type              = KjArray;
          contextP->value.firstChildP = NULL;
          contextP->lastChild         = NULL;

          kjChildAdd(contextP, userContext);
          kjChildAdd(contextP, coreContextNodeP);
        }
      }
      else if (contextP->type == KjObject)
      {
        KjNode* contextArray     = kjArray(orionldState.kjsonP, "@context");
        KjNode* coreContextNodeP = kjString(orionldState.kjsonP, NULL, coreContextUrl);

        kjChildRemove(responseP, contextP);
        kjChildAdd(contextArray, contextP);
        kjChildAdd(contextArray, coreContextNodeP);
        kjChildAdd(responseP, contextArray);
      }
      else if (contextP->type == KjArray)
      {
        // Last item must be the core context
        KjNode* lastP = contextP->value.firstChildP;
        if (lastP == NULL)
        {
          KjNode* coreContextNodeP = kjString(orionldState.kjsonP, NULL, coreContextUrl);
          kjChildAdd(contextP, coreContextNodeP);
        }
        else
        {
          while (lastP->next != NULL)
            lastP = lastP->next;

          if ((lastP->type != KjString) || (strcmp(lastP->value.s, coreContextUrl) != 0))
          {
            KjNode* coreContextNodeP = kjString(orionldState.kjsonP, NULL, coreContextUrl);
            kjChildAdd(contextP, coreContextNodeP);
          }
        }
      }
    }
  }
  else if (responseP->type == KjArray)
  {
    for (KjNode* entityP = responseP->value.firstChildP; entityP != NULL; entityP = entityP->next)
    {
      coreContextToResponse(entityP);
    }
  }
}



// -----------------------------------------------------------------------------
//
// contextToPayload -
//
static void contextToPayload(void)
{
  // If no context node exists, create it with the default context
  if (orionldState.payloadContextNode == NULL)
  {
    if (orionldState.link == NULL)
      orionldState.payloadContextNode = kjString(orionldState.kjsonP, "@context", coreContextUrl);
    else
      orionldState.payloadContextNode = kjString(orionldState.kjsonP, "@context", orionldState.link);
  }

  if (orionldState.payloadContextNode == NULL)
  {
    orionldError(OrionldInternalError, "Out of memory", NULL, 500);
    return;
  }

  //
  // Response tree type:
  //   Object: Add @context node as first member
  //   Array:  Create object for the @context, add it to the new object and add the new object as first member of responseTree
  //
  if (orionldState.responseTree->type == KjObject)
  {
    KjNode* contextNode = kjLookup(orionldState.responseTree, "@context");

    if (contextNode == NULL)  // Not present - must add it
    {
      orionldState.payloadContextNode->next        = orionldState.responseTree->value.firstChildP;
      orionldState.responseTree->value.firstChildP = orionldState.payloadContextNode;
    }
  }
  else if (orionldState.responseTree->type == KjArray)
  {
    for (KjNode* rTreeItemP = orionldState.responseTree->value.firstChildP; rTreeItemP != NULL; rTreeItemP = rTreeItemP->next)
    {
      KjNode* contextNode = kjLookup(rTreeItemP, "@context");

      if (contextNode != NULL)  // @context already present in payload
        continue;

      if (orionldState.payloadContextNode == NULL)
      {
        if (orionldState.link == NULL)
          contextNode = kjString(orionldState.kjsonP, "@context", coreContextUrl);
        else
          contextNode = kjString(orionldState.kjsonP, "@context", orionldState.link);
      }
      else
        contextNode = kjClone(orionldState.kjsonP, orionldState.payloadContextNode);

      if (contextNode == NULL)
      {
        orionldError(OrionldInternalError, "Out of memory", NULL, 500);
        return;
      }

      contextNode->next = rTreeItemP->value.firstChildP;
      rTreeItemP->value.firstChildP = contextNode;
    }
  }
  else
  {
    // Any other type ??? Error
  }

  //
  // Add the core context to the response?
  //
  if ((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_CORE_CONTEXT_IN_RESPONSE) != 0)
  {
    if (orionldState.out.contentType == MT_JSONLD)
      coreContextToResponse(orionldState.responseTree);
  }
}



// -----------------------------------------------------------------------------
//
// dbGeoIndexes -
//
static void dbGeoIndexes(void)
{
  // sem_take
  for (int ix = 0; ix < orionldState.geoAttrs; ix++)
  {
    char eqName[512];

    strncpy(eqName, orionldState.geoAttrV[ix]->name, sizeof(eqName) - 1);
    dotForEq(eqName);
    if (dbGeoIndexLookup(orionldState.tenantP->tenant, eqName) == NULL)
    {
      if (experimental)
        mongocGeoIndexCreate(orionldState.tenantP, orionldState.geoAttrV[ix]->name);
      else
        mongoCppLegacyGeoIndexCreate(orionldState.tenantP, orionldState.geoAttrV[ix]->name);
    }
  }
  // sem_give
}



// -----------------------------------------------------------------------------
//
// uriParamSupport - are all given URI parameters supported by the service?
//
bool uriParamSupport(uint64_t supported, uint64_t given, char** detailP)
{
  if ((given & supported) == 0)
  {
    *detailP = (char*) uriParamName(given);
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// commaCount -
//
static int commaCount(char* s)
{
  int commas = 0;

  while (*s != 0)
  {
    if (*s == ',')
      ++commas;
    ++s;
  }

  return commas;
}



// -----------------------------------------------------------------------------
//
// pCheckAttrsParam -
//
static bool pCheckAttrsParam(void)
{
  if (orionldState.uriParams.attrs == NULL)
    return true;

  int   items     = commaCount(orionldState.uriParams.attrs) + 1;
  char* arraysDup = kaStrdup(&orionldState.kalloc, orionldState.uriParams.attrs);  // Keep original value of 'attrs'

  orionldState.in.attrList.items = items;
  orionldState.in.attrList.array = (char**) kaAlloc(&orionldState.kalloc, sizeof(char*) * items);

  if (orionldState.in.attrList.array == NULL)
  {
    KT_E("Out of memory (allocating an /attrs/ array of %d char pointers)", items);
    orionldError(OrionldInternalError, "Out of memory", "allocating the array for /attrs/ URI param", 500);
    return false;
  }

  int splitItems = kStringSplit(arraysDup, ',', orionldState.in.attrList.array, items);

  if (splitItems != items)
  {
    KT_E("kStringSplit didn't find exactly %d items (it found %d)", items, splitItems);
    orionldError(OrionldInternalError, "Internal Error", "kStringSplit does not agree with commaCount", 500);
    return false;
  }

  for (int item = 0; item < items; item++)
  {
    orionldState.in.attrList.array[item] = orionldAttributeExpand(orionldState.contextP, orionldState.in.attrList.array[item], true, NULL);  // Expand-function
  }

  return true;
}




// -----------------------------------------------------------------------------
//
// pCheckPickParam -
//
static bool pCheckPickParam(void)
{
  if (orionldState.uriParams.pick == NULL)
    return true;

  int   items     = commaCount(orionldState.uriParams.pick) + 1;
  char* arraysDup = kaStrdup(&orionldState.kalloc, orionldState.uriParams.pick);  // Keep original value of 'pick'

  orionldState.in.pickList.items = items;
  orionldState.in.pickList.array = (char**) kaAlloc(&orionldState.kalloc, sizeof(char*) * items);

  if (orionldState.in.pickList.array == NULL)
  {
    KT_E("Out of memory (allocating an /pick/ array of %d char pointers)", items);
    orionldError(OrionldInternalError, "Out of memory", "allocating the array for /pick/ URI param", 500);
    return false;
  }

  int splitItems = kStringSplit(arraysDup, ',', orionldState.in.pickList.array, items);

  if (splitItems != items)
  {
    KT_E("kStringSplit didn't find exactly %d items (it found %d)", items, splitItems);
    orionldError(OrionldInternalError, "Internal Error", "kStringSplit does not agree with commaCount", 500);
    return false;
  }

  //
  // NOTE:
  //   pick items are NOT EXPANDED as they're applied at the very end - when attribute names are compacted.
  //   Obviously, the same @context is used for compaction as would be used for expanding the pick items.
  //   Thus, expanding the pick items would be a waste of time.
  //

  return true;
}



// -----------------------------------------------------------------------------
//
// pCheckOmitParam -
//
static bool pCheckOmitParam(void)
{
  if (orionldState.uriParams.omit == NULL)
    return true;

  int   items     = commaCount(orionldState.uriParams.omit) + 1;
  char* arraysDup = kaStrdup(&orionldState.kalloc, orionldState.uriParams.omit);  // Keep original value of 'omit'

  orionldState.in.omitList.items = items;
  orionldState.in.omitList.array = (char**) kaAlloc(&orionldState.kalloc, sizeof(char*) * items);

  if (orionldState.in.omitList.array == NULL)
  {
    KT_E("Out of memory (allocating an /omit/ array of %d char pointers)", items);
    orionldError(OrionldInternalError, "Out of memory", "allocating the array for /omit/ URI param", 500);
    return false;
  }

  int splitItems = kStringSplit(arraysDup, ',', orionldState.in.omitList.array, items);

  if (splitItems != items)
  {
    KT_E("kStringSplit didn't find exactly %d items (it found %d)", items, splitItems);
    orionldError(OrionldInternalError, "Internal Error", "kStringSplit does not agree with commaCount", 500);
    return false;
  }

  //
  // NOTE:
  //   omit items are NOT EXPANDED as they're applied at the very end - when attribute names are compacted.
  //   Same reasoning as for pick items.
  //

  return true;
}



// -----------------------------------------------------------------------------
//
// pCheckEntityIdParam -
//
// NOTE
//   No need to check ORIONLD_SERVICE_OPTION_EXPAND_TYPE here as the URI-parameter 'type'
//   is only alloowed by those services that need expansion (GET /entities and GET /registrations)
//
static bool pCheckEntityIdParam(void)
{
  if (orionldState.uriParams.id == NULL)
    return true;

  if (orionldState.uriParams.id[0] == 0)
  {
    orionldError(OrionldBadRequestData, "Invalid Entity ID", "Empty String", 400);
    return false;
  }

  int   items     = commaCount(orionldState.uriParams.id) + 1;
  char* arraysDup = kaStrdup(&orionldState.kalloc, orionldState.uriParams.id);  // Keep original value of 'id'

  orionldState.in.idList.items = items;
  orionldState.in.idList.array = (char**) kaAlloc(&orionldState.kalloc, sizeof(char*) * items);

  if (orionldState.in.idList.array == NULL)
  {
    KT_E("Out of memory (allocating an /id/ array of %d char pointers)", items);
    orionldError(OrionldInternalError, "Out of memory", "allocating the array for /id/ URI param", 500);
    return false;
  }

  int splitItems = kStringSplit(arraysDup, ',', orionldState.in.idList.array, items);

  if (splitItems != items)
  {
    KT_E("kStringSplit didn't find exactly %d items (it found %d)", items, splitItems);
    orionldError(OrionldInternalError, "Internal Error", "kStringSplit does not agree with commaCount", 500);
    return false;
  }

  for (int item = 0; item < items; item++)
  {
    if (pCheckUri(orionldState.in.idList.array[item], "Entity ID in URI param", true) == false)
      return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// datasetIdList -
//
static bool datasetIdList(void)
{
  int   items     = commaCount(orionldState.uriParams.datasetId) + 1;
  char* arraysDup = kaStrdup(&orionldState.kalloc, orionldState.uriParams.datasetId);

  if (arraysDup == NULL)
  {
    KT_E("Out of memory (duplicating /datasetId/ URI param)");
    orionldError(OrionldInternalError, "Out of memory", "duplicating /datasetId/ URI param", 500);
    return false;
  }

  orionldState.in.datasetIdList.items = items;
  orionldState.in.datasetIdList.array = (char**) kaAlloc(&orionldState.kalloc, sizeof(char*) * items);

  if (orionldState.in.datasetIdList.array == NULL)
  {
    KT_E("Out of memory (allocating a /datasetId/ array of %d char pointers)", items);
    orionldError(OrionldInternalError, "Out of memory", "allocating the array for /datasetId/ URI param", 500);
    return false;
  }

  // Split on ',' preserving empty elements so the item count matches commaCount+1
  int   splitItems = 0;
  char* p          = arraysDup;
  orionldState.in.datasetIdList.array[splitItems++] = p;
  while (*p != 0)
  {
    if (*p == ',')
    {
      *p = 0;
      orionldState.in.datasetIdList.array[splitItems++] = p + 1;
    }
    ++p;
  }

  for (int item = 0; item < items; item++)
  {
    if (pCheckUri(orionldState.in.datasetIdList.array[item], "datasetId in URI param", true) == false)
    {
      orionldError(OrionldInternalError, "Invalid datasetId", orionldState.in.datasetIdList.array[item], 400);
      return false;
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// pCheckEntityTypeParam -
//
// NOTE
//   No need to check ORIONLD_SERVICE_OPTION_EXPAND_TYPE here as the URI-parameter 'type'
//   is only allowed by those services that need expansion (GET /entities and GET /registrations)
//
static bool pCheckEntityTypeParam(void)
{
  if (orionldState.uriParams.type == NULL)
    return true;

  int   items     = commaCount(orionldState.uriParams.type) + 1;
  char* arraysDup = kaStrdup(&orionldState.kalloc, orionldState.uriParams.type);  // Keep original value of 'type'

  orionldState.in.typeList.items = items;
  orionldState.in.typeList.array = (char**) kaAlloc(&orionldState.kalloc, sizeof(char*) * items);

  if (orionldState.in.typeList.array == NULL)
  {
    KT_E("Out of memory (allocating an /type/ array of %d char pointers)", items);
    orionldError(OrionldInternalError, "Out of memory", "allocating the array for /type/ URI param", 500);
    return false;
  }

  int splitItems = kStringSplit(arraysDup, ',', orionldState.in.typeList.array, items);

  if (splitItems != items)
  {
    KT_E("kStringSplit didn't find exactly %d items (it found %d)", items, splitItems);
    orionldError(OrionldInternalError, "Internal Error", "kStringSplit does not agree with commaCount", 500);
    return false;
  }

  for (int item = 0; item < items; item++)
  {
    orionldState.in.typeList.array[item] = orionldContextItemExpand(orionldState.contextP, orionldState.in.typeList.array[item], true, NULL);  // Expand-function
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// pCheckUriParamGeoProperty -
//
static bool pCheckUriParamGeoProperty()
{
  if (orionldState.uriParams.geoproperty == NULL)
    return true;

  if ((strcmp(orionldState.uriParams.geoproperty, "location")         != 0) &&
      (strcmp(orionldState.uriParams.geoproperty, "observationSpace") != 0) &&
      (strcmp(orionldState.uriParams.geoproperty, "operationSpace")   != 0))
  {
    orionldState.uriParams.geoproperty = orionldAttributeExpand(orionldState.contextP, orionldState.uriParams.geoproperty, true, NULL);  // Expand-function
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// pCheckUriParamGeometryProperty -
//
static bool pCheckUriParamGeometryProperty()
{
  if (orionldState.uriParams.geometryProperty == NULL)
  {
    if (orionldState.out.contentType == MT_GEOJSON)
    {
      orionldState.uriParams.geometryProperty  = (char*) "location";
      orionldState.in.geometryPropertyExpanded = (char*) "location";
    }
  }
  else
  {
    if ((strcmp(orionldState.uriParams.geometryProperty, "location")         != 0) &&
        (strcmp(orionldState.uriParams.geometryProperty, "observationSpace") != 0) &&
        (strcmp(orionldState.uriParams.geometryProperty, "operationSpace")   != 0))
    {
      orionldState.in.geometryPropertyExpanded = orionldAttributeExpand(orionldState.contextP, orionldState.uriParams.geometryProperty, true, NULL);
    }
    else
      orionldState.in.geometryPropertyExpanded = orionldState.uriParams.geometryProperty;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// pCheckPayloadEntityType -
//
static bool pCheckPayloadEntityType(void)
{
  if ((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_EXPAND_TYPE) == ORIONLD_SERVICE_OPTION_EXPAND_TYPE)
  {
    if (orionldState.payloadTypeNode != NULL)
      orionldState.payloadTypeNode->value.s = orionldContextItemExpand(orionldState.contextP, orionldState.payloadTypeNode->value.s, true, NULL);  // Expand-function
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// pCheckUrlPathAttributeName -
//
static bool pCheckUrlPathAttributeName(void)
{
  if ((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_EXPAND_ATTR) == ORIONLD_SERVICE_OPTION_EXPAND_ATTR)
  {
    orionldState.in.pathAttrExpanded = orionldAttributeExpand(orionldState.contextP, orionldState.wildcard[1], true, NULL);  // Expand-function
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// pCheckExpandValuesParam -
//
static bool pCheckExpandValuesParam(void)
{
  if (orionldState.uriParams.expandValues == NULL)
    return true;

  int   items     = commaCount(orionldState.uriParams.expandValues) + 1;
  char* arraysDup = kaStrdup(&orionldState.kalloc, orionldState.uriParams.expandValues);  // To not destroy the original value

  orionldState.in.expandValuesList.items = items;
  orionldState.in.expandValuesList.array = (char**) kaAlloc(&orionldState.kalloc, sizeof(char*) * items);

  if (orionldState.in.expandValuesList.array == NULL)
  {
    KT_E("Out of memory (allocating an /expandValues/ array of %d char pointers)", items);
    orionldError(OrionldInternalError, "Out of memory", "allocating the array for /expandValues/ URI param", 500);
    return false;
  }

  int splitItems = kStringSplit(arraysDup, ',', orionldState.in.expandValuesList.array, items);

  if (splitItems != items)
  {
    KT_E("kStringSplit didn't find exactly %d items (it found %d)", items, splitItems);
    orionldError(OrionldInternalError, "Internal Error", "kStringSplit does not agree with commaCount", 500);
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// uriParamExpansion -
//
// Expand attribute names and entity types.
// Convert comma separated lists (attrs + pick + type + id + ...) into arrays.
//
// Doing the "type" node from the payload body as well. Not a URI param, but close enough
//
static bool uriParamExpansion(void)
{
  if (pCheckEntityIdParam()            == false) return false;
  if (pCheckEntityTypeParam()          == false) return false;
  if (pCheckAttrsParam()               == false) return false;
  if (pCheckPickParam()                == false) return false;
  if (pCheckOmitParam()                == false) return false;
  if (pCheckUriParamGeoProperty()      == false) return false;
  if (pCheckUriParamGeometryProperty() == false) return false;
  if (pCheckPayloadEntityType()        == false) return false;
  if (pCheckUrlPathAttributeName()     == false) return false;
  if (pCheckExpandValuesParam()        == false) return false;  // This one isn't expanded, it's just a StringArray of attribute names for VocabularyProperty

  // Can't do anything about 'q' - needs to be parsed first - expansion done in 'orionld/q/qParse.cpp'

  return true;
}



// -----------------------------------------------------------------------------
//
// performanceHeader -
//
static void performanceHeader(void)
{
  struct timespec now;
  struct timespec delta;

  kTimeGet(&now);

  delta.tv_sec  = now.tv_sec  - orionldState.timestamp.tv_sec;
  delta.tv_nsec = now.tv_nsec - orionldState.timestamp.tv_nsec;

  if (delta.tv_nsec < 0)
  {
    delta.tv_sec  -= 1;
    delta.tv_nsec += 1000000000;
  }

  char dValue[64];
  snprintf(dValue, sizeof(dValue) - 1, "%d.%09d", (int) delta.tv_sec, (int) delta.tv_nsec);
  orionldHeaderAdd(&orionldState.out.headers, HttpPerformance, dValue, 0);
}



// -----------------------------------------------------------------------------
//
// mhdConnectionTreat -
//
// The @context is completely taken care of here in this function.
// Service routines will only use the @context for lookups, everything else is done here, once and for all
//
// What does this function do?
//
//   First of all, this is a callback function, it is called by MHD (libmicrohttpd) when MHD has received an entire
//   request, with HTTP Headers, URI parameters and ALL the payload.
//
//   Actually, that is not entirely true. The callback function for MHD is set to 'connectionTreat', from lib/rest/rest.cpp,
//   and 'connectionTreat' has been programmer to call this function when the entire request has been read.
//
//
//   01. Check for predected error
//   02. Look up the Service
//   03. Check for empty payload for POST/PATCH/PUT
//   04. Parse the payload
//   05. Check for empty payload ( {}, [] )
//   06. Lookup "@context" member, remove it from the request tree - same with "entity::id" and "entity::type" if the request type needs it
//       - orionldState.payloadContextTree    (KjNode*)
//       - orionldState.payloadEntityIdTree   (KjNode*)
//       - orionldState.payloadEntityTypeTree (KjNode*)
//   07. Check for HTTP Link header
//   08. Make sure Context-Type is consistent with HTTP Link Header and Payload Context
//   09. Make sure @context member is valid
//   10. Check the Accept header and decide output MIME-type
//   11. Make sure the HTTP Header "Link" is valid
//   12. Check the @context in HTTP Header
//   13. if (Link):     orionldState.contextP = orionldContextFromUrl()
//   14. if (@context): orionldState.contextP orionldContextFromTree()
//   15. if (@context != SimpleString): Create OrionldContext with 13|14
//   16. if (@context != SimpleString): Insert context in context cache
//   17. Call the SERVICE ROUTINE
//   18. If the service routine failed (returned FALSE), but no HTTP status ERROR code is set, the HTTP status code defaults to 400
//   19. Check for existing responseTree, in case of httpStatusCode >= 400 (except for 405)
//   20. If (Accept: JSONLD): Add orionldState.payloadContextTree to orionldState.responseTree
//   21. If (Accept: JSON):   Set HTTP Header "Link" to orionldState.contextP->url
//   22. Render response tree
//   23. IF accept == app/json, add the Link HTTP header
//   24. REPLY
//   25. Cleanup
//   26. DONE
//
MHD_Result mhdConnectionTreat(void)
{
  bool     contextToBeCashed    = false;
  bool     serviceRoutineResult = false;

  kpromCounterInc(promNgsildRequests);

  if (orionldState.serviceP == NULL)
    goto respond;

  if (orionldState.serviceP->mintaka == true)
  {
    // Set up tenant for mintaka routes - needed for TRoE database access
    if (orionldState.tenantName != NULL)
      orionldState.tenantP = orionldTenantGet(orionldState.tenantName);
    else
      orionldState.tenantP = &tenant0;

    serviceRoutineResult = orionldState.serviceP->serviceRoutine();
    goto respond;
  }

  if (orionldState.serviceP->notImplemented == true)
  {
    serviceRoutineResult = orionldState.serviceP->serviceRoutine();
    goto respond;
  }

  // If OPTIONS verb, we skip all checks, go straight to the service routine
  if (orionldState.verb == HTTP_OPTIONS)
    goto serviceRoutine;

  //
  // Predetected Error from mhdConnectionInit?
  //
  if (orionldState.httpStatusCode != 200)
    goto respond;

  //
  // Check if text/plain was requested but the service doesn't support it
  //
  if (orionldState.in.acceptTextPlain == true)
  {
    if ((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_ACCEPT_TEXT_PLAIN) == 0)
    {
      orionldError(OrionldBadRequestData, "Invalid Accept mime-type", "text/plain not supported for this endpoint", 406);
      goto respond;
    }
  }

  if ((orionldState.in.contentLength > 0) && (orionldState.verb != HTTP_POST) && (orionldState.verb != HTTP_PATCH) && (orionldState.verb != HTTP_PUT))
  {
    orionldError(OrionldBadRequestData, "Unexpected payload body", verbToString(orionldState.verb), 400);
    goto respond;
  }

  //
  // Any URI param given but not supported?
  // No validity check if OPTIONS verb is used
  //
  if (orionldState.verb != HTTP_OPTIONS)
  {
    char* detail = (char*) "no detail";
    if ((orionldState.uriParams.mask != 0) && uriParamSupport(orionldState.serviceP->uriParams, orionldState.uriParams.mask, &detail) == false)
    {
      orionldError(OrionldBadRequestData, "Unsupported URI parameter", detail, 400);
      goto respond;
    }

    if ((orionldState.uriParams.orderBy != NULL) && (orionldState.uriParams.local == false))
    {
      orionldError(OrionldOperationNotSupported, "Not supported URL parameter", "The URL parameter 'orderBy' only works if also 'local' is set", 501);
      goto respond;
    }
  }

  //
  // If a tenant is used (HTTP Header NGSILD-Tenant) and it's not any of:
  //   * POST /ngsi-ld/v1/entities
  //   * POST /ngsi-ld/v1/entityOperations/create
  //   * POST /ngsi-ld/v1/entityOperations/upsert
  // then if the tenant doesn't exist, an error must be returned (404)
  //
  // The characteristics of the service (if create ot just check for existence) is taken care of by setting (or not)
  // serviceP->options to ORIONLD_SERVICE_OPTION_MAKE_SURE_TENANT_EXISTS in orionldServiceInit.cpp (restServicePrepare)
  //
  if (orionldState.tenantName != NULL)
  {
    if ((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_MAKE_SURE_TENANT_EXISTS) == ORIONLD_SERVICE_OPTION_MAKE_SURE_TENANT_EXISTS)
    {
      if (orionldState.tenantP == &tenant0)  // Tenant given (then it can't be the default tenant) but, it's still the default tenant???
      {
        //
        // Tenant does not exist in the tenant cache of this broker
        // However, some other broker (load balancer) might have created the tenant!
        //
        if (mongocTenantExists(orionldState.tenantName) == false)
        {
          orionldError(OrionldNonExistingTenant, "No such tenant", orionldState.tenantName, 404);
          goto respond;
        }
        else
        {
          // Add tenant to the tenant cache
          orionldState.tenantP = orionldTenantCreate(orionldState.tenantName, false, true);
        }
      }
    }
    else
      orionldState.tenantP = orionldTenantGet(orionldState.tenantName);
  }
  else
    orionldState.tenantP = &tenant0;  // No tenant give - default tenant used

  //
  // 03. Check for empty payload for POST/PATCH/PUT
  //
  if (((orionldState.verb == HTTP_POST) || (orionldState.verb == HTTP_PATCH) || (orionldState.verb == HTTP_PUT)) && (payloadEmptyCheck() == false))
    goto respond;


  //
  // Save a copy of the incoming payload before it is destroyed during kjParse AND
  // parse the payload, and check for empty payload, also, find @context in payload and check it's OK
  //
  if (orionldState.in.payload != NULL)
  {
    if ((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_CLONE_PAYLOAD) == ORIONLD_SERVICE_OPTION_CLONE_PAYLOAD)
      orionldState.in.payloadCopy = kaStrdup(&orionldState.kalloc, orionldState.in.payload);

    if (payloadParseAndExtractSpecialFields(&contextToBeCashed) == false)
      goto respond;
  }

  //
  // 05. Check the Content-Type
  //
  if ((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_NO_CONTEXT_TYPE_CHECK) == 0)
  {
    if (contentTypeCheck() == false)
      goto respond;
  }

  //
  // 07. Check the @context in HTTP Header, if present
  //
  // NOTE: orionldState.link is set by orionldHttpHeaderReceive() called by mhdConnectionInit()
  //
  // NOTE: Some requests don't use the context and thus should simply ignore the Link header
  //
  if ((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_NO_CONTEXT_NEEDED) == 0)
  {
    // Treat inline context?
    if (orionldState.payloadContextNode != NULL)
    {
      bool implicitlyCreated = false;
      bool allDone           = false;

      KT_T(KtContextCacheStats, "Got an @context in the payload body (type %s)", kjValueType(orionldState.payloadContextNode->type));

      //
      // Simplify and if need be, flatten array
      //
      if (orionldState.payloadContextNode->type == KjArray)
      {
        int arrayItems = 0;
        orionldContextSimplify(orionldState.payloadContextNode, &arrayItems);

        if (arrayItems == 0)
        {
          // All array items were Core Context URLs; replace the emptied KjArray with a named Core Context string.
          orionldState.payloadContextNode = kjString(orionldState.kjsonP, "@context", coreContextUrl);
          if (orionldState.payloadContextNode == NULL)
          {
            orionldError(OrionldInternalError, "Out of memory", NULL, 500);
            goto respond;
          }
          orionldState.contextP = orionldCoreContextP;
          allDone = true;
        }
        else if ((arrayItems == 1) && (orionldState.payloadContextNode->value.firstChildP != NULL) &&
                 (orionldState.payloadContextNode->value.firstChildP->type == KjString))
        {
          KT_T(KtContextInBody, "@context is an array with a single URI inside - flattening");
          char* contextName = orionldState.payloadContextNode->name;  // "@context" - kept for the flattened node

          orionldState.payloadContextNode       = orionldState.payloadContextNode->value.firstChildP;
          orionldState.payloadContextNode->name = contextName;
          orionldState.contextP = orionldContextFromUrl(orionldState.payloadContextNode->value.s, orionldState.payloadContextNode->value.s);
          if (orionldState.contextP == NULL)
          {
            KT_W("Unable to resolve @context '%s'", orionldState.payloadContextNode->value.s);
            if (orionldState.pd.status < 300)
              orionldError(OrionldLdContextNotAvailable, "Unable to resolve @context", orionldState.payloadContextNode->value.s, 504);
            goto respond;
          }
          KT_T(KtContextInBody, "All done: orionldState.contextP->url: '%s'", orionldState.contextP->url);
          allDone = true;
        }
      }

      if ((orionldState.serviceP->serviceRoutine == orionldPostSubscriptions) || (orionldState.serviceP->serviceRoutine == orionldPatchSubscription))
      {
        implicitlyCreated = true;
        KT_T(KtContextCacheStats, "And the service is Subscription Creation");
      }

      if (allDone == true)
        goto allDone;

      OrionldProblemDetails pd = { OrionldBadRequestData, (char*) "naught", (char*) "naught", 0 };

      char* id  = NULL;
      char* url = NULL;

      //
      // Inline contexts in sub/reg-creation go to the context cache
      // But, not if the context is a simple string, e.g.:
      //   "@context": "https://fiware.github.io/NGSI-LD_TestSuite/ldContext/testContext.jsonld"
      //
      if (((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_CREATE_CONTEXT) != 0) && (orionldState.payloadContextNode->type != KjString))
        url = orionldContextUrlGenerate(&id);

      orionldState.contextP = orionldContextFromTree(url, OrionldContextFromInline, id, orionldState.payloadContextNode);
      if ((orionldState.contextP == NULL) || (orionldState.pd.status >= 400))
        goto respond;

      if (pd.status == 200)  // got an array with only Core Context
        orionldState.contextP = orionldCoreContextP;

      if (pd.status >= 400)
        goto respond;

      if (implicitlyCreated == true)
      {
        if (orionldState.payloadContextNode->type != KjString)
        {
          orionldState.contextP->origin = OrionldContextFromInline;
          orionldState.contextP->kind   = OrionldContextHosted;
          orionldContextCachePersist(orionldState.contextP, false);
        }
      }

      if ((orionldState.contextP != orionldCoreContextP) && (implicitlyCreated == true))
        orionldState.contextP->kind = OrionldContextImplicit;  // Too late - the context is already in mongo
    }
  }

 allDone:

  KT_T(KtUserContext, "orionldState.contextP at %p", orionldState.contextP);
  KT_T(KtUserContext, "Core Context at          %p", orionldCoreContextP);
  if (orionldState.contextP == orionldCoreContextP)
  {
    if (defaultUserContextP != NULL)
    {
      KT_T(KtUserContext, "Using the default user context (%s)", defaultUserContextUrl);
      orionldState.contextP = defaultUserContextP;
    }
    else
    {
      KT_T(KtUserContext, "No default user context, using only the core context");
      orionldState.contextP = orionldCoreContextP;
    }
  }

  KT_T(KtUserContext, "orionldState.contextP: '%s'", orionldState.contextP->url);
  KT_T(KtUserContext, "-------------------------------------------");
  if (orionldState.link == NULL)
    orionldState.link = orionldState.contextP->url;


  //
  // @context is in place, even if in the payload body.
  // It is now possible to expand attribute names and entity types for the URI parameters.
  // Only exception is for batch operations that can have a number of @contexts in their entity arrays.
  // But, those operations don't support the affected URI params anyways, so, no probs
  //
  if (uriParamExpansion() == false)
    goto respond;

  //
  // Fix the array of datasetIds, if present
  //
  if ((orionldState.uriParams.datasetId != NULL) && ((orionldState.uriParams.mask & ORIONLD_URIPARAM_DATASETID_LIST) == ORIONLD_URIPARAM_DATASETID_LIST))
  {
    if (datasetIdList() == false)
      goto respond;
  }

  // -----------------------------------------------------------------------------
  //
  // Call the SERVICE ROUTINE
  //
  PERFORMANCE(serviceRoutineStart);
 serviceRoutine:
  if (orionldState.requestTree != NULL)
    KT_TREE(orionldState.requestTree, "Request Payload Body", KtRequest);

  KT_T(55, "Calling service routine");
  KT_T(55, "serviceP->serviceRoutine: %p", orionldState.serviceP->serviceRoutine);
  KT_T(55, "orionldGetMetrics:        %p", orionldGetMetrics);
  serviceRoutineResult = orionldState.serviceP->serviceRoutine();

  PERFORMANCE(serviceRoutineEnd);
  if (orionldState.in.performance == true)
    performanceHeader();

  //
  // If the service routine failed (returned FALSE), but no HTTP status ERROR code is set,
  // the HTTP status code defaults to 400
  //
  if (serviceRoutineResult == false)
  {
    if (orionldState.httpStatusCode < 400)
      orionldState.httpStatusCode = 400;
  }
  else  // Service Routine worked
  {
    if (orionldState.geoAttrs > 0)
      dbGeoIndexes();
  }

 respond:

  //
  // For error responses, there is ALWAYS payload, describing the error
  // If, for some reason (bug!) this payload is missing, then we add a generic error response here
  //
  // The only exception is 405 that has no payload - the info comes in the "Accepted" HTTP header.
  //
  if ((orionldState.pd.status >= 400) && (orionldState.responseTree == NULL) && (orionldState.pd.status != 405))
  {
    pdTreeCreate(&orionldState.pd);
    orionldState.httpStatusCode = orionldState.pd.status;
  }

  //
  // On error, the Content-Type is always "application/json" and there is NO Link header
  //
  if (orionldState.httpStatusCode >= 400)
  {
    kpromCounterInc(promNgsildRequestsFailed);
    orionldState.noLinkHeader  = true;   // We don't want the Link header for erroneous requests
    serviceRoutineResult       = false;  // Just in case ...
    // MimeType handled in mhdReply()
  }

  //
  // Normally, the @context is returned in the HTTP Link header if:
  // * Accept: appplication/json
  // * No Error
  //
  // Need to discuss any exceptions with ISG CIM.
  // E.g.
  //   What if "Accept: application/ld+json" in a creation request?
  //   Creation requests have no payload data in the response so the context can't be put in the payload ...
  //
  // What is clear is that no @context is to be returned for error reponses.
  // Also, if there is no payload data in the response, no need for @context
  // Also, GET /.../contexts/{context-id} should NOT give back the link header
  //
  if ((serviceRoutineResult == true) && (orionldState.noLinkHeader == false) && (orionldState.responseTree != NULL))
  {
    if ((orionldState.out.contentType != MT_JSONLD) && (orionldState.httpStatusCode != 204))
      httpHeaderLinkAdd(orionldState.link);
  }


  //
  // Is there a KJSON response tree to render?
  //
  if (orionldState.responseTree != NULL)
  {
    //
    // Should a @context be added to the response payload?
    //
    bool addContext = ((orionldState.serviceP        != NULL)    &&
                       (orionldState.linkHeaderAdded == false)   &&
                       ((orionldState.serviceP->options & ORIONLD_SERVICE_OPTION_DONT_ADD_CONTEXT_TO_RESPONSE_PAYLOAD) == 0) &&
                       (orionldState.out.contentType == MT_JSONLD)  &&
                       (orionldState.httpStatusCode   < 300));

    if (addContext)
      contextToPayload();
  }

  //
  // Enqueue response
  //
  if (orionldState.verb == HTTP_HEAD)
  {
    orionldState.responseTree = NULL;

    if (orionldState.httpStatusCode == 200)
      orionldState.httpStatusCode = 204;
  }

  mhdReply(orionldState.responseTree);    // orionldState.responsePayload freed and NULLed by mhdReply()

  PERFORMANCE(requestPartEnd);

  // Record request duration in seconds
  struct timespec now;
  kTimeGet(&now);
  double duration = (now.tv_sec - orionldState.timestamp.tv_sec) +
                    (now.tv_nsec - orionldState.timestamp.tv_nsec) / 1000000000.0;
  kpromHistogramObserve(promRequestDuration, duration);

  // Decrement active connections counter
  kpromGaugeSub(promConnectionsActive, 1);

  return MHD_YES;
}
