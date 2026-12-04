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
extern "C"
{
#include "ktrace/kTrace.h"                                          // KT_*
#include "kprom/kprom.h"                                            // kpromCounterInc
#include "kalloc/kaStrdup.h"                                        // kaStrdup
}

#include "common/sem.h"                                             // cacheSemTake, cacheSemGive
#include "orionld/types/SubCacheItem.h"                             // SubCacheItem
#include "orionld/common/orionldState.h"                            // promNotifications, cSubCounters
#include "orionld/common/traceLevels.h"                             // KTrace levels
#include "orionld/subCache/subCacheItemLookup.h"                    // subCacheItemLookup
#include "orionld/subCache/subCacheItemCountersFlush.h"             // subCacheItemCountersCapture, ...FlushDb
#include "orionld/notifications/notificationSuccess.h"              // Own interface



// -----------------------------------------------------------------------------
//
// notificationSuccess -
//
// 'subP' may be a per-request snapshot; the live cache item is owned by the subscription
// cache and may have changed by the time of the write. Re-look it up by subId under the
// cache semaphore and apply the counters to the live item (if it still exists). The
// database flush is done AFTER releasing the semaphore - it pops a mongoc client, which
// must not block on a pool checkout while the cache semaphore is held.
//
void notificationSuccess(SubCacheItem* subP, const double timestamp)
{
  const char* subId = subP->subId;

  KT_T(KtNotificationStats, "%s: notification success", subId);
  kpromCounterInc(promNotifications);

  SubCounters counters;
  bool        flushDue = false;

  cacheSemTake(__FUNCTION__, "notification success - updating counters");

  SubCacheItem* liveP = (orionldState.tenantP != NULL)? subCacheItemLookup(orionldState.tenantP->subCache, subId) : NULL;
  if (liveP != NULL)
  {
    liveP->lastSuccess          = timestamp;
    liveP->lastNotificationTime = timestamp;
    liveP->consecutiveErrors    = 0;
    liveP->deltas.timesSent    += 1;

    //
    // Flush to the database? 'deltas.timesSent' counts every attempt since the last
    // flush, successful or not. cSubCounters == 0 turns the flushing off altogether.
    //
    if ((cSubCounters != 0) && (liveP->deltas.timesSent >= cSubCounters))
    {
      subCacheItemCountersCapture(liveP, false, &counters);
      counters.subId = kaStrdup(&orionldState.kalloc, counters.subId);  // must outlive the semaphore
      flushDue = (counters.subId != NULL);
    }
  }

  cacheSemGive(__FUNCTION__, "notification success - updating counters");

  if (flushDue == true)
    subCacheItemCountersFlushDb(orionldState.tenantP, &counters);
}
