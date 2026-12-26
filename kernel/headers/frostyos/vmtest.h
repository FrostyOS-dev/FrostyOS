/*
Copyright (©) 2026  Frosty515

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#ifndef _FROSTYOS_VMTEST_H
#define _FROSTYOS_VMTEST_H

#include "types.h"

enum VMT_Ioctls {
    VMT_GET_STATS      = 0x564D5400,
    VMT_RESET_COUNTERS = 0x564D5401,
    VMT_BALLOON        = 0x564D5402,
    VMT_SELFTEST       = 0x564D5403,
    VMT_WRITEBACK_ALL  = 0x564D5404,
    VMT_SET_FLUSH      = 0x564D5405,
    VMT_RECLAIM        = 0x564D5406,
    VMT_DROP_CACHES    = 0x564D5407
};

enum VMT_SELFTESTS {
    VMT_SELFTEST_FRAMETABLE   = 1,
    VMT_SELFTEST_PIN_TRUNCATE = 2,
    VMT_SELFTEST_PIN_RELEASE  = 3,
    VMT_SELFTEST_ANON_PIN     = 4,
    VMT_SELFTEST_MAPCOUNT     = 5,
    VMT_SELFTEST_REMAP_DIRTY  = 6,
    VMT_SELFTEST_ACCESSED     = 7
};

enum VMT_FrameStates {
    VMT_FS_UNMANAGED   = 0,
    VMT_FS_FREE        = 1,
    VMT_FS_KERNEL      = 2,
    VMT_FS_ANON        = 3,
    VMT_FS_BACKED      = 4,
    VMT_FS_PAGETABLE   = 5,
    VMT_FS_RESERVED    = 6,
    VMT_FS_ANON_KERNEL = 7,
    VMT_FS_COUNT       = 8
};

typedef struct VMTCounters {
    _u64 pagerReads, pagerWrites;
    _u64 readErrors, writeErrors;
    _u64 faultWaits;
    _u64 evictions;
    _u64 reclaimScanned, reclaimSkipped, reclaimEvicted;
    _u64 memoryWaits, oomFailures;
    _u64 minFreeSeen;
    _u64 dirtyFrames;
} VMTCounters;

typedef struct VMTStats {
    _u64 frameCounts[VMT_FS_COUNT];
    _u64 managedFrames;
    _u64 mappedFrames;
    _u64 orphanFrames;
    _u64 dirtyFlagged;
    _u64 pmmFreePages;
    _u64 pmmTotalPages;
    _u64 balloonPages;
    _u64 balloonFloor;
    _u64 wmMin, wmLow, wmHigh;
    VMTCounters counters;
} VMTStats;

#endif /* _FROSTYOS_VMTEST_H */