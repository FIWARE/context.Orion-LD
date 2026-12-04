#ifndef SRC_LIB_ORIONLD_SUBCACHE_SUBCACHEITEMCOUNTERSFLUSH_H_
#define SRC_LIB_ORIONLD_SUBCACHE_SUBCACHEITEMCOUNTERSFLUSH_H_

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
#include <stdint.h>                                              // uint32_t
#include "orionld/types/OrionldTenant.h"                         // OrionldTenant
#include "orionld/types/SubCacheItem.h"                          // SubCacheItem



// -----------------------------------------------------------------------------
//
// SubCounters - the values a counter flush writes to the database
//
// Used to split the flush into an in-memory part (done while the cache semaphore
// is held) and a database part (done after it is released) - the DB write pops a
// mongoc client and must not run under the cache semaphore (it can block on a checkout).
//
typedef struct SubCounters
{
  const char*  subId;
  bool         ngsild;
  uint32_t     timesSent;
  uint32_t     timesFailed;
  double       lastNotificationTime;
  double       lastSuccess;
  double       lastFailure;
  bool         forcedToPause;
} SubCounters;



// -----------------------------------------------------------------------------
//
// subCacheItemCountersCapture - apply the counters to the cache item IN MEMORY and
// capture the values to be written to the database. Does NOT touch the database.
// It mutates sciP->subTree and sciP->deltas: the notification path calls it with the
// cache semaphore held; the periodic flush (subCachesCountersFlush) does not take it.
//
extern void subCacheItemCountersCapture(SubCacheItem* sciP, bool forcedToPause, SubCounters* countersP);



// -----------------------------------------------------------------------------
//
// subCacheItemCountersFlushDb - write the captured counters to the database.
// MUST be called with the cache semaphore NOT held (it pops a mongoc client).
//
extern void subCacheItemCountersFlushDb(OrionldTenant* tenantP, const SubCounters* countersP);



// -----------------------------------------------------------------------------
//
// subCacheItemCountersFlush - push the notification counters to the database
//
// The tenant is a parameter and not taken from orionldState: the sub-cache
// refresher is a thread of its own, with no request and thus no tenant.
// Convenience wrapper (capture + DB) for callers that do NOT hold the semaphore.
//
extern void subCacheItemCountersFlush(OrionldTenant* tenantP, SubCacheItem* sciP, bool forcedToPause);

#endif  // SRC_LIB_ORIONLD_SUBCACHE_SUBCACHEITEMCOUNTERSFLUSH_H_
