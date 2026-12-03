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
#include <stdio.h>                                               // snprintf
#include <string.h>                                              // strlen, memcpy
#include <bson/bson.h>                                           // bson_t, ...

extern "C"
{
#include "kalloc/kaAlloc.h"                                      // kaAlloc
#include "kjson/KjNode.h"                                        // KjNode
}

#include "orionld/common/orionldState.h"                         // orionldState
#include "orionld/common/dotForEq.h"                             // dotForEq
#include "orionld/types/StringArray.h"                           // StringArray
#include "orionld/mongoc/mongocAuxAttributesFilter.h"            // Own interface



// -----------------------------------------------------------------------------
//
// mongocAuxAttrPathBuild - "prefix" + attribute name (with dots replaced), on the stack buffer if it fits
//
char* mongocAuxAttrPathBuild(char* stackBuf, size_t stackSize, const char* prefix, size_t prefixLen, const char* name, int* outLen)
{
  size_t nameLen = strlen(name);
  size_t total   = prefixLen + nameLen;
  char*  buf     = stackBuf;

  if (total + 1 > stackSize)
  {
    buf = kaAlloc(&orionldState.kalloc, total + 1);
    if (buf == NULL)
      return NULL;
  }

  memcpy(buf, prefix, prefixLen);
  memcpy(buf + prefixLen, name, nameLen + 1);
  dotForEq(buf + prefixLen);
  *outLen = (int) total;
  return buf;
}



// -----------------------------------------------------------------------------
//
// mongocAuxAttributesFilter -
//
bool mongocAuxAttributesFilter(bson_t* mongoFilterP, StringArray* attrList, bson_t* projectionP, const char* geojsonGeometry, bool entityIdsOnly)
{
  char    pathBuf[512];
  bson_t  exists;
  bool    geojsonGeometryToProjection = (geojsonGeometry == NULL)? false : true;  // if GEOJSON, the "geometry" must be present

  if (entityIdsOnly == true)
    geojsonGeometryToProjection = false;

  bson_init(&exists);
  bson_append_int32(&exists, "$exists", 7, 1);

  //
  // Remember, an attribute may be either in "attrs", or "@datasets", or both ...
  // Example filter for attr A1 and A2:
  //
  // { $or: [ { attrs.A1: {$exists: 1} }, { attrs.A2: {$exists: 1} }, { @datasets.A1: {$exists: 1}}, { @datasets.A2: {$exists: 1}} ] }
  //
  bson_t array;
  bson_init(&array);

  char num[16];
  int  arrayIdx = 0;

  //
  // First "attrs.X"
  //
  for (int ix = 0; ix < attrList->items; ix++)
  {
    int   len  = 0;
    char* path = mongocAuxAttrPathBuild(pathBuf, sizeof(pathBuf), "attrs.", 6, attrList->array[ix], &len);
    if (path == NULL)
    {
      bson_destroy(&array);
      bson_destroy(&exists);
      return false;
    }

    bson_t attrExists;
    bson_init(&attrExists);

    bson_append_document(&attrExists, path, len, &exists);

    if (entityIdsOnly == false)
      bson_append_bool(projectionP, path, len, true);

    int numLen = snprintf(num, sizeof(num), "%d", arrayIdx++);
    bson_append_document(&array, num, numLen, &attrExists);

    bson_destroy(&attrExists);

    if ((geojsonGeometry != NULL) && (strcmp(attrList->array[ix], geojsonGeometry) == 0))
    {
      geojsonGeometryToProjection = false;  // Already present - no need to add to projection
    }
  }

  //
  // Then "@datasets.X" - geojsonGeometryToProjection is already taken care of by "attrs" loop
  //
  if (entityIdsOnly == false)
  {
    for (int ix = 0; ix < attrList->items; ix++)
    {
      int   len  = 0;
      char* path = mongocAuxAttrPathBuild(pathBuf, sizeof(pathBuf), "@datasets.", 10, attrList->array[ix], &len);
      if (path == NULL)
      {
        bson_destroy(&array);
        bson_destroy(&exists);
        return false;
      }

      bson_t attrExists;
      bson_init(&attrExists);

      bson_append_document(&attrExists, path, len, &exists);
      bson_append_bool(projectionP, path, len, true);

      int numLen = snprintf(num, sizeof(num), "%d", arrayIdx++);
      bson_append_document(&array, num, numLen, &attrExists);

      bson_destroy(&attrExists);
    }
  }

  bson_append_array(mongoFilterP, "$or", 3, &array);
  bson_destroy(&array);

  if (geojsonGeometryToProjection == true)
  {
    int   len  = 0;
    char* path = mongocAuxAttrPathBuild(pathBuf, sizeof(pathBuf), "attrs.", 6, geojsonGeometry, &len);
    if (path == NULL)
    {
      bson_destroy(&exists);
      return false;
    }

    bson_append_bool(projectionP, path, len, true);
    orionldState.geoPropertyFromProjection = true;

    // What about the dataset ... ?
  }

  bson_destroy(&exists);
  return true;
}
