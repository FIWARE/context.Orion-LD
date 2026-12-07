/*
*
* Copyright 2021 FIWARE Foundation e.V.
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
#include <unistd.h>                                              // NULL
#include <mongoc/mongoc.h>                                       // mongoc driver

#include "orionld/common/orionldState.h"                         // orionldState, mongocPool
#include "orionld/mongoc/mongocConnectionRelease.h"              // Own interface



// -----------------------------------------------------------------------------
//
// mongocConnectionRelease - destroy the collection handles of the connection and push the client back to the pool
//
// The collection handles belong to the client - after the push they are dangling, and the next mongocConnectionGet
// on this thread would reuse them with another client. So they go first, every time.
//
// NOTE, this "construct" with NULLing the mongoc_collection_t pointers before actually calling mongoc_collection_destroy is a
// desperate attempt to fix the issue #1499 (moved here from requestCompleted).
//
void mongocConnectionRelease(void)
{
  mongoc_collection_t* contextsP      = orionldState.mongoc.contextsP;
  mongoc_collection_t* entitiesP      = orionldState.mongoc.entitiesP;
  mongoc_collection_t* subscriptionsP = orionldState.mongoc.subscriptionsP;
  mongoc_collection_t* registrationsP = orionldState.mongoc.registrationsP;

  orionldState.mongoc.contextsP      = NULL;
  orionldState.mongoc.entitiesP      = NULL;
  orionldState.mongoc.subscriptionsP = NULL;
  orionldState.mongoc.registrationsP = NULL;

  if (contextsP      != NULL)  mongoc_collection_destroy(contextsP);
  if (entitiesP      != NULL)  mongoc_collection_destroy(entitiesP);
  if (subscriptionsP != NULL)  mongoc_collection_destroy(subscriptionsP);
  if (registrationsP != NULL)  mongoc_collection_destroy(registrationsP);

  if (orionldState.mongoc.client != NULL)
  {
    mongoc_client_pool_push(mongocPool, orionldState.mongoc.client);
    orionldState.mongoc.client = NULL;
  }
}
