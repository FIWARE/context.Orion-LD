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
#include <string.h>                                            // strdup
#include <strings.h>                                           // bzero
#include <stdlib.h>                                            // realloc

extern "C"
{
#include "ktrace/kTrace.h"                                     // KT_*
}

#include "orionld/types/MqttConnection.h"                      // MqttConnection
#include "orionld/common/traceLevels.h"                        // KTrace levels
#include "orionld/mqtt/mqttConnect.h"                          // mqttConnect
#include "orionld/mqtt/mqttConnectionList.h"                   // Mqtt Connection List
#include "orionld/mqtt/mqttConnectionDestroy.h"                  // mqttConnectionDestroy
#include "orionld/mqtt/mqttConnectionAdd.h"                    // Own interface



// -----------------------------------------------------------------------------
//
// mqttConnectionAdd -
//
// Called with mqttConnectionListMutex taken
//
MqttConnection* mqttConnectionAdd
(
  bool           mqtts,
  const char*    username,
  const char*    password,
  const char*    host,
  unsigned short port,
  const char*    version
)
{
  // Any empty slots?
  int slot = -1;
  for (int ix = 0; ix < mqttConnectionListIx; ix++)
  {
    if (mqttConnectionList[ix] == NULL)
    {
      slot = ix;
      break;
    }
  }

  if (slot == -1)
  {
    if (mqttConnectionListIx >= mqttConnectionListSize)
    {
      MqttConnection** newList = (MqttConnection**) realloc(mqttConnectionList, sizeof(MqttConnection*) * (mqttConnectionListSize + 20));

      if (newList == NULL)
      {
        KT_E("Internal Error (out of memory growing the MQTT connection list)");
        return NULL;
      }

      bzero(&newList[mqttConnectionListSize], sizeof(MqttConnection*) * 20);
      mqttConnectionList      = newList;
      mqttConnectionListSize += 20;
    }

    slot = mqttConnectionListIx;
  }

  //
  // Each connection is a block of its own - the list may be realloc'd while
  // another thread is using a connection (see mqttConnectionGet)
  //
  MqttConnection* mqP = (MqttConnection*) calloc(1, sizeof(MqttConnection));

  if (mqP == NULL)
  {
    KT_E("Internal Error (out of memory allocating an MQTT connection)");
    return NULL;
  }

  mqP->host     = strdup(host);
  mqP->port     = port;
  mqP->username = (username != NULL)? strdup(username) : NULL;
  mqP->password = (password != NULL)? strdup(password) : NULL;
  mqP->version  = (version  != NULL)? strdup(version)  : NULL;
  mqP->mqtts    = mqtts;

  if (mqttConnect(mqP, mqtts, username, password, host, port, version) == false)
  {
    KT_E("Internal Error (mqttConnect failed)");
    mqttConnectionDestroy(mqP);
    return NULL;
  }

  mqttConnectionList[slot] = mqP;

  KT_T(KtMqtt, "Added an MQTT connection for %s:%d (user: '%s', pwd: '%s', ver: '%s')", mqP->host, mqP->port, mqP->username, mqP->password, mqP->version);
  if (slot == mqttConnectionListIx)
    ++mqttConnectionListIx;
  KT_T(KtMqtt, "mqttConnectionListIx is now %d", mqttConnectionListIx);

  return mqP;
}
