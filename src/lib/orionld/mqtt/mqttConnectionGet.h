#ifndef SRC_LIB_ORIONLD_MQTT_MQTTCONNECTIONGET_H_
#define SRC_LIB_ORIONLD_MQTT_MQTTCONNECTIONGET_H_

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
#include "orionld/types/MqttConnection.h"                      // MqttConnection



// -----------------------------------------------------------------------------
//
// mqttConnectionGet - look up (or connect) an MQTT connection and mark it in use
//
// Every successful call must be followed by mqttConnectionDone once the connection is no longer used
// eitherScheme: the legacy notification path - accept an MQTTS connection as well (and connect over MQTT if none)
//
extern MqttConnection* mqttConnectionGet(bool mqtts, const char* username, const char* password, const char* host, unsigned short port, const char* version, bool eitherScheme);

#endif  // SRC_LIB_ORIONLD_MQTT_MQTTCONNECTIONGET_H_
