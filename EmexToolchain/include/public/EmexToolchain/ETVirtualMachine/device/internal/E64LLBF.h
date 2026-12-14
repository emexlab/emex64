/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) 2026 emexlab
 *
 * This file is part of emex64.
 *
 * emex64 is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * emex64 is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with emex64. If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef E64LLBF_H
#define E64LLBF_H

#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/Support/ETPersistentStore.h>
#include <EmexToolchain/ETVirtualMachine/device/base.h>

#define EMEX64_LLBF_SIZE            0x100000ULL
#define EMEX64_LLBF_SECTOR_SIZE     0x1000ULL

/* registers */
#define LLBF_REG_CTRL               0x00
#define LLBF_REG_STATUS             0x08
#define LLBF_REG_CAPACITY           0x10
#define LLBF_REG_OFFSET             0x18
#define LLBF_REG_DATA               0x20
#define LLBF_REG_ERASE_SIZE         0x28
#define LLBF_REG_DMA_ADDR           0x30

/* control commands */
#define LLBF_CTRL_ERASE             (1ULL << 0)
#define LLBF_CTRL_LOCK              (1ULL << 1)
#define LLBF_CTRL_FLUSH             (1ULL << 2)
#define LLBF_CTRL_CLEAR_ERROR       (1ULL << 3)

/* status flags */
#define LLBF_STATUS_READY           (1ULL << 0)
#define LLBF_STATUS_BUSY            (1ULL << 1)
#define LLBF_STATUS_ERROR           (1ULL << 2)
#define LLBF_STATUS_LOCKED          (1ULL << 3)

/* im lazy now */
typedef struct __E64LLBF {
    EFObject header;
    EFFileHandleRef persistentHandle;
    UInt64 ctrl;
    UInt64 status;
    UInt64 capacity;
    UInt64 offset;
    UInt64 data;
    UInt64 eraseSize;
    UInt64 dmaAddr;
} *__E64LLBF;

typedef struct __E64LLBF *E64LLBFRef;

EFTypeID E64LLBFGetTypeID(void);

E64LLBFRef E64LLBFCreate(EFAllocatorRef allocatorRef, ETPersistentStoreRef persistentStore);

E64MMIORegionRef E64LLBFCopyMMIORegion(EFAllocatorRef allocatorRef, E64LLBFRef sysCfgRef);

#endif /* E64LLBF_H */
