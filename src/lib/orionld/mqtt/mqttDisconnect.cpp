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
#include <stdlib.h>                                            // free
#include <strings.h>                                           // bzero
#include <MQTTClient.h>                                        // MQTT Client header

extern "C"
{
#include "ktrace/kTrace.h"                                     // KT_*
}

#include "orionld/types/MqttConnection.h"                      // MqttConnection
#include "orionld/common/traceLevels.h"                        // KTrace levels
#include "orionld/mqtt/mqttConnectionLookup.h"                 // mqttConnectionLookup
#include "orionld/mqtt/mqttConnectionList.h"                     // mqttConnectionList, mqttConnectionListMutex
#include "orionld/mqtt/mqttConnectionDestroy.h"                  // mqttConnectionDestroy
#include "orionld/mqtt/mqttDisconnect.h"                       // Own Interface



// -----------------------------------------------------------------------------
//
// mqttDisconnect -
//
void mqttDisconnect(bool mqtts, const char* host, unsigned short port, const char* username, const char* password, const char* version)
{
  //
  // What if the connection is used by more than one subscription?
  // In such case I can't disconnect!  (just decrease by 1 and return)
  //
  pthread_mutex_lock(&mqttConnectionListMutex);

  MqttConnection* mcP = mqttConnectionLookup(mqtts, host, port, username, password, version);
  if (mcP == NULL)
  {
    pthread_mutex_unlock(&mqttConnectionListMutex);
    return;
  }

  mcP->connections -= 1;
  if (mcP->connections > 0)
  {
    pthread_mutex_unlock(&mqttConnectionListMutex);
    return;
  }

  KT_T(KtMqtt, "Disconnection for %s/%s", mcP->host, mcP->username);

  //
  // Out of the list, so no new notification finds it.
  // A notification in progress may still be using it - then the last one destroys it (mqttConnectionDone)
  //
  for (int ix = 0; ix < mqttConnectionListIx; ix++)
  {
    if (mqttConnectionList[ix] == mcP)
    {
      mqttConnectionList[ix] = NULL;
      break;
    }
  }

  mcP->removed = true;
  bool destroy = (mcP->inUse == 0);

  pthread_mutex_unlock(&mqttConnectionListMutex);

  if (destroy)
    mqttConnectionDestroy(mcP);
}
