/*
*
* Copyright 2019 FIWARE Foundation e.V.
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
#include "kalloc/kaAlloc.h"                                      // kaAlloc
#include "kalloc/kaStrdup.h"                                     // kaStrdup
#include "khash/khash.h"                                         // KHashTable, KHashListItem, khashItemAdd, ...
#include "kjson/KjNode.h"                                        // KjNode, kjValueType
}

#include "orionld/types/OrionldProblemDetails.h"                 // OrionldProblemDetails, orionldProblemDetailsFill
#include "orionld/types/OrionldContextItem.h"                    // OrionldContextItem
#include "orionld/types/OrionldContext.h"                        // OrionldContext, OrionldContextHashTables
#include "orionld/common/orionldState.h"                         // orionldState, kalloc
#include "orionld/common/kallocGuard.h"                          // kallocGuardTake, kallocGuardGive
#include "orionld/common/traceLevels.h"                          // KTrace levels
#include "orionld/context/orionldCoreContext.h"                  // orionldDefaultUrl, orionldDefaultUrlLen
#include "orionld/contextCache/orionldContextCache.h"            // ORIONLD_CONTEXT_CACHE_HASH_ARRAY_SIZE
#include "orionld/context/orionldContextPrefixExpand.h"          // orionldContextPrefixExpand
#include "orionld/context/orionldContextHashTablesFill.h"        // Own interface



// -----------------------------------------------------------------------------
//
// hashTablesFill - the body of orionldContextHashTablesFill
//
// Everything here is allocated from contextP->kallocP - either directly, or indirectly via
// khashItemAdd, which allocates from the arena its hash table was created with. The caller holds the
// kalloc guard for the whole duration, so the early returns don't have to release anything.
//
static bool hashTablesFill(OrionldContext* contextP, KjNode* keyValueTree, OrionldProblemDetails* pdP)
{
  KAlloc*                   kaP             = contextP->kallocP;
  OrionldContextHashTables* hashP           = &contextP->context.hash;
  KHashTable*               nameHashTableP  = hashP->nameHashTable;
  KHashTable*               valueHashTableP = hashP->valueHashTable;

  for (KjNode* kvP = keyValueTree->value.firstChildP; kvP != NULL; kvP = kvP->next)
  {
    //
    // Two new fields, neither String nor Object were introduced in the Core Context version 1.8
    //
    if (strcmp(kvP->name, "@version") == 0)
    {
      // FIXME: Keep the JSON-LD version ?
      continue;
    }
    else if (strcmp(kvP->name, "@protected") == 0)
    {
      // FIXME: Keep the JSON-LD protection bool ?
      continue;
    }

    //
    // JSON-LD 1.1, 9.15: a term (or a keyword like @vocab, @base, @language) may be null.
    // A null term is "decoupled" - it has no IRI mapping. Orion-LD drops it from the user context,
    // so the name is expanded as if the term wasn't there (core context, else the default URL).
    //
    if (kvP->type == KjNull)
    {
      KT_T(KtContextItem, "Dropping the null term '%s' from the context", kvP->name);
      continue;
    }

    OrionldContextItem* hiP = (OrionldContextItem*) kaAlloc(kaP, sizeof(OrionldContextItem));

    hiP->name = kaStrdup(kaP, kvP->name);
    hiP->type = NULL;

    if (kvP->type == KjString)
      hiP->id = kvP->value.s;  // Will be allocated in pass II
    else if (kvP->type == KjObject)
    {
      KjNode* idP   = NULL;
      KjNode* typeP = NULL;

      //
      // Find @id, @type - JSON-LD 1.1, 9.15.1: both may be null, otherwise they're strings
      //
      for (KjNode* itemP = kvP->value.firstChildP; itemP != NULL; itemP = itemP->next)
      {
        if      (strcmp(itemP->name, "@id")   == 0)  idP   = itemP;
        else if (strcmp(itemP->name, "@type") == 0)  typeP = itemP;
      }

      if ((idP != NULL) && (idP->type != KjString) && (idP->type != KjNull))
      {
        KT_W("Bad Input (invalid JSON type for the @id of '%s': %s)", kvP->name, kjValueType(idP->type));
        orionldProblemDetailsFill(pdP, OrionldBadRequestData, "Invalid @context - @id must be a JSON String or null", kvP->name, 400);
        return false;
      }

      if ((typeP != NULL) && (typeP->type != KjString) && (typeP->type != KjNull))
      {
        KT_W("Bad Input (invalid JSON type for the @type of '%s': %s)", kvP->name, kjValueType(typeP->type));
        orionldProblemDetailsFill(pdP, OrionldBadRequestData, "Invalid @context - @type must be a JSON String or null", kvP->name, 400);
        return false;
      }

      // "@id": null - decoupled term, dropped (see the null term above)
      if ((idP != NULL) && (idP->type == KjNull))
      {
        KT_T(KtContextItem, "Dropping the term '%s' with a null @id from the context", kvP->name);
        continue;
      }

      // "@type": null - no type coercion
      if ((typeP != NULL) && (typeP->type == KjString))
        hiP->type = kaStrdup(kaP, typeP->value.s);

      if (idP != NULL)
        hiP->id = idP->value.s;  // Will be allocated in pass II
      else if (orionldDefaultUrl != NULL)
      {
        //
        // No @id - valid JSON-LD (e.g. { "@type": "@id" }): the term expands with @vocab.
        // That's the default URL - the same IRI the term would get if it wasn't in the context at all,
        // but the @type is kept.
        //
        int   nameLen = strlen(kvP->name);
        char* id      = (char*) kaAlloc(&orionldState.kalloc, orionldDefaultUrlLen + nameLen + 1);

        strcpy(id, orionldDefaultUrl);
        strcpy(&id[orionldDefaultUrlLen], kvP->name);
        hiP->id = id;  // Will be allocated in pass II
      }
      else
        hiP->id = NULL;  // No default URL yet (it's the core context being loaded) - error below
    }
    else
    {
      KT_W("Bad Input (invalid value type for '%s': %s)", kvP->name, kjValueType(kvP->type));
      orionldProblemDetailsFill(pdP, OrionldBadRequestData, "Invalid key-value in @context", kvP->name, 400);
      return false;
    }

    if ((hiP->id == NULL) || (hiP->id[0] == 0))
    {
      KT_W("Bad Input (NULL value for key '%s')", kvP->name);

      pdP->type   = OrionldBadRequestData;
      pdP->title  = (char*) "NULL value for key in context";
      pdP->detail = (char*) kvP->name;
      pdP->status = 400;

      return false;
    }

    // KT_T(KtContextItem, "Adding '%s' -> '%s' to hash table for context '%s' (step 1)", hiP->name, hiP->id, contextP->url);
    khashItemAdd(nameHashTableP,  hiP->name, hiP);
  }


  //
  // Second pass, to fix prefix expansion in the values, and to create the valueHashTable
  // In this pass, the 'id' (value) is copied from the request thread's arena (that's where
  // orionldContextPrefixExpand puts it) into the context's own arena
  //
  for (int slot = 0; slot < ORIONLD_CONTEXT_CACHE_HASH_ARRAY_SIZE; ++slot)
  {
    KHashListItem* itemP = nameHashTableP->array[slot];

    while (itemP != NULL)
    {
      //
      // Expand if the value contains a colon
      //
      OrionldContextItem* hashItemP = (OrionldContextItem*) itemP->data;
      char*               colonP    = strchr(hashItemP->id, ':');

      if (colonP != NULL)
        hashItemP->id = orionldContextPrefixExpand(contextP, hashItemP->id, colonP);

      hashItemP->id = kaStrdup(kaP, hashItemP->id);
      khashItemAdd(valueHashTableP, hashItemP->id, hashItemP);

      // KT_T(KtContextItem, "Fixed '%s' -> '%s' in hash table for context '%s' (step 2)", hashItemP->name, hashItemP->id, contextP->url);

      itemP = itemP->next;
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// orionldContextHashTablesFill -
//
bool orionldContextHashTablesFill(OrionldContext* contextP, KjNode* keyValueTree, OrionldProblemDetails* pdP)
{
  kallocGuardTake(contextP->kallocP);
  bool ok = hashTablesFill(contextP, keyValueTree, pdP);
  kallocGuardGive(contextP->kallocP);

  return ok;
}
