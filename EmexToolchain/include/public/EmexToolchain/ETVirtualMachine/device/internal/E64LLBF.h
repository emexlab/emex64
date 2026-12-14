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
#include <EmexToolchain/ETVirtualMachine/E64MMIOBus.h>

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
#define LLBF_REG_ERROR              0x38

/* control commands */
#define LLBF_CTRL_ERASE             (1ULL << 0)
#define LLBF_CTRL_LOCK              (1ULL << 1)
#define LLBF_CTRL_FLUSH             (1ULL << 2)
#define LLBF_CTRL_CLEAR_ERROR       (1ULL << 3)
#define LLBF_CTRL_READ              (1ULL << 4)
#define LLBF_CTRL_WRITE             (1ULL << 5)

/* status flags */
#define LLBF_STATUS_READY           (1ULL << 0)
#define LLBF_STATUS_BUSY            (1ULL << 1)
#define LLBF_STATUS_ERROR           (1ULL << 2)
#define LLBF_STATUS_LOCKED          (1ULL << 3)

/* errors */
#define LLBF_ERROR_DMA_UNMAPPED     (1ULL << 0)
#define LLBF_ERROR_DMA_RANGE        (1ULL << 1)
#define LLBF_ERROR_NO_MEMORY        (1ULL << 2)
#define LLBF_ERROR_FLASH_READ       (1ULL << 3)
#define LLBF_ERROR_FLASH_WRITE      (1ULL << 4)
#define LLBF_ERROR_FLASH_ERASE      (1ULL << 5)
#define LLBF_ERROR_FLASH_FLUSH      (1ULL << 6)
#define LLBF_ERROR_LOCKED           (1ULL << 7)
#define LLBF_ERROR_OFFSET           (1ULL << 8)
#define LLBF_ERROR_NEEDS_ERASE      (1ULL << 9)
#define LLBF_ERROR_COMMAND          (1ULL << 10)
#define LLBF_ERROR_MMIO_ACCESS      (1ULL << 11)
#define LLBF_ERROR_BUSY             (1ULL << 12)

struct E64LLBFDMARange {
    UInt8 *bytes;
    UInt64 base;
    UInt64 size;
};

/* im lazy now */
typedef struct __E64LLBF {
    EFObject header;
    EFFileHandleRef persistentHandle;
    UInt64 ctrl;
    UInt64 status;
    UInt64 error;
    UInt64 capacity;
    UInt64 offset;
    UInt64 data;
    UInt64 eraseSize;
    UInt64 dmaAddr;
    struct E64LLBFDMARange sram;
    struct E64LLBFDMARange dram;
    pthread_mutex_t mutex;
    Boolean mutexInitialized;
} *__E64LLBF;

typedef struct __E64LLBF *E64LLBFRef;

EFTypeID E64LLBFGetTypeID(void);

E64LLBFRef E64LLBFCreate(EFAllocatorRef allocatorRef, ETPersistentStoreRef persistentStore);
E64MMIORegionRef E64LLBFCopyMMIORegion(EFAllocatorRef allocatorRef, E64LLBFRef llbfRef);

Boolean E64LLBFSetDMARange(E64LLBFRef llbfRef, void *bytes, UInt64 physicalBase, UInt64 size);

#endif /* E64LLBF_H */
