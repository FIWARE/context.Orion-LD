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
#include <stdlib.h>                                            // free

#include <MQTTClient.h>                                        // MQTTClient_disconnect, MQTTClient_destroy

#include "orionld/types/MqttConnection.h"                      // MqttConnection
#include "orionld/mqtt/mqttConnectionDestroy.h"                // Own interface



// -----------------------------------------------------------------------------
//
// mqttConnectionDestroy -
//
void mqttConnectionDestroy(MqttConnection* mqP)
{
  if (mqP->client != NULL)
  {
    if (MQTTClient_isConnected(mqP->client))
      MQTTClient_disconnect(mqP->client, 10000);

    MQTTClient_destroy(&mqP->client);
  }

  if (mqP->host     != NULL)      free(mqP->host);
  if (mqP->username != NULL)      free(mqP->username);
  if (mqP->password != NULL)      free(mqP->password);
  if (mqP->version  != NULL)      free(mqP->version);

  free(mqP);
}
