/*
*
* Copyright 2018 FIWARE Foundation e.V.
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
#include <limits.h>                                            // INT_MAX
#include <stdint.h>                                            // SIZE_MAX
#include <stdio.h>                                             // snprintf
#include <stdlib.h>                                            // malloc, realloc
#include <string.h>                                            // memcpy

extern "C"
{
#include "ktrace/kTrace.h"                                     // KT_*
#include "kalloc/kaStrdup.h"                                   // kaStrdup
}

#include "orionld/types/OrionLdRestService.h"                 // OrionLdRestService
#include "orionld/common/orionldState.h"                       // orionldState
#include "orionld/common/orionldError.h"                       // orionldError
#include "orionld/mhd/mhdConnectionPayloadRead.h"              // Own interface



// -----------------------------------------------------------------------------
//
// payloadGrowCapacity - smallest power of two >= max(8192, needed)
//
static size_t payloadGrowCapacity(size_t needed)
{
  size_t cap = 8192;

  while ((cap < needed) && (cap <= (SIZE_MAX >> 1)))
    cap <<= 1;

  return (cap < needed)? needed : cap;
}



// -----------------------------------------------------------------------------
//
// mhdConnectionPayloadRead -
//
MHD_Result mhdConnectionPayloadRead
(
  size_t*          upload_data_size,
  const char*      upload_data
)
{
  size_t  dataLen = *upload_data_size;

  //
  // Unknown service (404/405), unimplemented stub (501), or request already rejected in
  // mhdConnectionInit: mhdConnectionTreat jumps straight to respond without reading payload.
  // Drain the body cleanly instead of writing it to preallocReqBuf in this case.
  //
  // mhdConnectionInit sets an error status whenever it leaves serviceP as NULL, so the status
  // is what is checked here. Programs that use this function without the service table
  // (ftClient) have no serviceP at all and must still get their payload.
  //
  if ((orionldState.httpStatusCode >= 400) || ((orionldState.serviceP != NULL) && (orionldState.serviceP->notImplemented == true)))
  {
    *upload_data_size = 0;
    return MHD_YES;
  }

  //
  // If the HTTP header says the request is bigger than inReqPayloadMaxSize,
  // just silently "eat" the entire message.
  //
  // The problem occurs when the broker is lied to and there aren't orionldState.in.contentLength
  // bytes to read.
  // When this happens, MHD blocks until it times out (MHD_OPTION_CONNECTION_TIMEOUT defaults to 5 seconds),
  // and the broker isn't able to respond. MHD just closes the connection.
  // Question asked in mhd mailing list.
  //
  // See github issue:
  //   https://github.com/telefonicaid/fiware-orion/issues/2761
  //
  if ((orionldState.in.contentLength < 0) || ((unsigned long long) orionldState.in.contentLength > inReqPayloadMaxSize))
  {
    //
    // Errors can't be returned yet, postpone ...
    //
    *upload_data_size = 0;
    return MHD_YES;
  }

  //
  // Enforce the runtime max payload limit on the accumulated size as it grows.
  //
  if ((orionldState.in.payloadSize < 0) ||
      (dataLen > (size_t) INT_MAX) ||
      ((size_t) orionldState.in.payloadSize > (size_t) INT_MAX - dataLen) ||
      (dataLen > inReqPayloadMaxSize) ||
      ((unsigned long long) orionldState.in.payloadSize > inReqPayloadMaxSize - dataLen))
  {
    char detail[256];

    snprintf(detail, sizeof(detail), "payload size exceeds max size supported: %llu", inReqPayloadMaxSize);
    orionldError(OrionldBadRequestData, "Request Entity too large", detail, 413);
    *upload_data_size = 0;
    return MHD_YES;
  }

  size_t payloadSize = (size_t) orionldState.in.payloadSize;
  size_t needed      = payloadSize + dataLen;
  size_t neededAlloc = needed + 1;

  if (orionldState.in.payload == NULL)
  {
    if ((orionldState.in.contentLength >= (int) sizeof(orionldState.preallocReqBuf)) ||
        (neededAlloc > sizeof(orionldState.preallocReqBuf)))
    {
      size_t cap = (orionldState.in.contentLength >= (int) sizeof(orionldState.preallocReqBuf))
                     ? (size_t) orionldState.in.contentLength + 1
                     : payloadGrowCapacity(neededAlloc);
      if (cap < neededAlloc)
        cap = payloadGrowCapacity(neededAlloc);

      orionldState.in.payload = (char*) malloc(cap);
      if (orionldState.in.payload == NULL)
      {
        KT_E("Out of memory!!!");
        return MHD_NO;
      }
    }
    else
      orionldState.in.payload = orionldState.preallocReqBuf;
  }
  else if (orionldState.in.payload == orionldState.preallocReqBuf)
  {
    if (neededAlloc > sizeof(orionldState.preallocReqBuf))
    {
      size_t newCap = payloadGrowCapacity(neededAlloc);
      char*  buf    = (char*) malloc(newCap);
      if (buf == NULL)
      {
        KT_E("Out of memory!!!");
        return MHD_NO;
      }
      memcpy(buf, orionldState.preallocReqBuf, payloadSize);
      orionldState.in.payload = buf;
    }
  }
  else
  {
    bool   contentSized = (orionldState.in.contentLength >= (int) sizeof(orionldState.preallocReqBuf)) &&
                          (payloadSize <= (size_t) orionldState.in.contentLength);
    size_t knownCap     = contentSized? ((size_t) orionldState.in.contentLength + 1)
                                      : payloadGrowCapacity(payloadSize + 1);
    if (neededAlloc > knownCap)
    {
      size_t newCap = payloadGrowCapacity(neededAlloc);
      char*  buf    = (char*) realloc(orionldState.in.payload, newCap);
      if (buf == NULL)
      {
        KT_E("Out of memory!!!");
        return MHD_NO;
      }
      orionldState.in.payload = buf;
    }
  }

  // Copy the chunk
  memcpy(&orionldState.in.payload[payloadSize], upload_data, dataLen);

  // Add to the size of the accumulated read buffer
  orionldState.in.payloadSize = (int) needed;

  // Zero-terminate the payload
  orionldState.in.payload[orionldState.in.payloadSize] = 0;

  // Acknowledge the data and return
  *upload_data_size = 0;

  return MHD_YES;
}
