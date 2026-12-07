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
#include <string.h>                                     // strncpy, bzero
#include <vector>                                       // std::vector

#include "orionld/types/KeyValue.h"                     // KeyValue



// -----------------------------------------------------------------------------
//
// keyValueAdd -
//
void keyValueAdd(std::vector<KeyValue>* array, const char* key, const char* value)
{
  KeyValue kv;

  bzero(&kv, sizeof(kv));  // Too long strings are cut - and still zero-terminated
  strncpy(kv.key,   key,   sizeof(kv.key) - 1);
  strncpy(kv.value, value, sizeof(kv.value) - 1);

  array->push_back(kv);
}
