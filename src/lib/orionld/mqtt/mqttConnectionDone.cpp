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
#include <pthread.h>                                           // pthread_mutex_lock

#include "orionld/types/MqttConnection.h"                      // MqttConnection
#include "orionld/mqtt/mqttConnectionList.h"                   // mqttConnectionListMutex
#include "orionld/mqtt/mqttConnectionDestroy.h"                // mqttConnectionDestroy
#include "orionld/mqtt/mqttConnectionDone.h"                   // Own interface



// -----------------------------------------------------------------------------
//
// mqttConnectionDone -
//
// If the last subscription using the connection was removed meanwhile (mqttDisconnect), the connection is
// out of the list already, and the last notification in progress destroys it
//
void mqttConnectionDone(MqttConnection* mqP)
{
  pthread_mutex_lock(&mqttConnectionListMutex);
  mqP->inUse -= 1;
  bool destroy = (mqP->removed == true) && (mqP->inUse == 0);
  pthread_mutex_unlock(&mqttConnectionListMutex);

  if (destroy)
    mqttConnectionDestroy(mqP);
}
