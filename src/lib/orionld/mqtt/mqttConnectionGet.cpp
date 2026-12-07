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
#include "orionld/mqtt/mqttConnectionLookup.h"                 // mqttConnectionLookup
#include "orionld/mqtt/mqttConnectionAdd.h"                    // mqttConnectionAdd
#include "orionld/mqtt/mqttConnectionGet.h"                    // Own interface



// -----------------------------------------------------------------------------
//
// mqttConnectionGet -
//
// The connect (if needed) is done with the list locked, so two notifications can't both connect
//
MqttConnection* mqttConnectionGet(bool mqtts, const char* username, const char* password, const char* host, unsigned short port, const char* version, bool eitherScheme)
{
  pthread_mutex_lock(&mqttConnectionListMutex);

  MqttConnection* mqP = mqttConnectionLookup(mqtts, host, port, username, password, version);

  if ((mqP == NULL) && (eitherScheme == true))
    mqP = mqttConnectionLookup(!mqtts, host, port, username, password, version);

  if (mqP == NULL)
    mqP = mqttConnectionAdd(mqtts, username, password, host, port, version);

  if (mqP != NULL)
    mqP->inUse += 1;

  pthread_mutex_unlock(&mqttConnectionListMutex);

  return mqP;
}
