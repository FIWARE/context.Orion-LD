/*
*
* Copyright 2026 FIWARE Foundation e.V.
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
#include <string.h>                                                  // strncpy
#include <string>                                                    // std::string

#include "mongo/client/dbclient.h"                                   // MongoDB C++ Client Legacy Driver

extern "C"
{
#include "kjson/KjNode.h"                                            // KjNode
}

#include "mongoBackend/MongoGlobal.h"                                // getMongoConnection, releaseMongoConnection, ...

#include "orionld/common/orionldState.h"                             // orionldState
#include "orionld/common/dotForEq.h"                                 // dotForEq
#include "orionld/mongoCppLegacy/mongoCppLegacyEntitySubAttributesDelete.h"  // Own interface



// -----------------------------------------------------------------------------
//
// mongoCppLegacyEntitySubAttributesDelete -
//
// One single update: $unset of 'attrs.<attrNameEq>.md.<subAttrNameEq>' for each sub-attribute,
// and $pull of the sub-attribute names from 'attrs.<attrNameEq>.mdNames'
//
bool mongoCppLegacyEntitySubAttributesDelete(const char* entityId, const char* attrNameEq, KjNode* subAttrV)
{
  std::string              attrPath = std::string("attrs.") + attrNameEq;
  mongo::BSONObjBuilder    unset;
  mongo::BSONArrayBuilder  names;

  for (KjNode* nameP = subAttrV->value.firstChildP; nameP != NULL; nameP = nameP->next)
  {
    char subAttrNameEq[512];

    strncpy(subAttrNameEq, nameP->value.s, sizeof(subAttrNameEq) - 1);
    subAttrNameEq[sizeof(subAttrNameEq) - 1] = 0;
    dotForEq(subAttrNameEq);

    unset.append(attrPath + ".md." + subAttrNameEq, 1);
    names.append(nameP->value.s);
  }

  mongo::BSONObjBuilder filter;
  filter.append("_id.id", entityId);

  mongo::BSONObj update = BSON("$unset" << unset.obj() <<
                               "$pull"  << BSON(attrPath + ".mdNames" << BSON("$in" << names.arr())));

  mongo::DBClientBase*  connectionP = getMongoConnection();
  mongo::Query          query(filter.obj());

  connectionP->update(orionldState.tenantP->entities, query, update, false, false);
  releaseMongoConnection(connectionP);

  return true;
}
