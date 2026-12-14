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

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/E64LLBF.h>
#include <EmexToolchain/ETVirtualMachine/E64Machine.h>
#include <EmexToolchain/ETVirtualMachine/E64Core.h>

#define LLBF_SRAM_START 0x00040000ULL
#define LLBF_SRAM_END   0x00400000ULL

static Boolean __E64LLBFFail(__E64LLBF llbf,
                             UInt64 flags)
{
    llbf->error |= flags;
    llbf->status |= LLBF_STATUS_ERROR;
    return false;
}

static Boolean __E64LLBFRange(UInt64 offset,
                              UInt64 length,
                              UInt64 size)
{
    return offset <= size && length <= size - offset;
}

static Boolean __E64LLBFReadFile(int fd,
                                 void *buffer,
                                 size_t length,
                                 UInt64 offset)
{
    UInt8 *bytes = buffer;
    while(length != 0)
    {
        ssize_t result = pread(fd, bytes, length, (off_t)offset);
        if(result < 0 && errno == EINTR)
        {
            continue;
        }
        if(result <= 0)
        {
            return false;
        }
        bytes += (size_t)result;
        offset += (UInt64)result;
        length -= (size_t)result;
    }
    return true;
}

static Boolean __E64LLBFWriteFile(int fd,
                                  const void *buffer,
                                  size_t length,
                                  UInt64 offset)
{
    const UInt8 *bytes = buffer;
    while(length != 0)
    {
        ssize_t result = pwrite(fd, bytes, length, (off_t)offset);
        if(result < 0 && errno == EINTR)
        {
            continue;
        }
        if(result <= 0)
        {
            return false;
        }
        bytes += (size_t)result;
        offset += (UInt64)result;
        length -= (size_t)result;
    }
    return true;
}

static int __E64LLBFGetFD(__E64LLBF llbf)
{
    return EFFileHandleGetFileDescriptor(llbf->persistentHandle);
}

static Boolean __E64LLBFInitializeFile(int fd)
{
    struct stat st;
    if(fd < 0 || fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
    {
        return false;
    }
    if(st.st_size == (off_t)EMEX64_LLBF_SIZE)
    {
        return true;
    }
    if(st.st_size != 0)
    {
        return false;
    }

    UInt8 erased[EMEX64_LLBF_SECTOR_SIZE];
    memset(erased, 0xff, sizeof(erased));
    for(UInt64 offset = 0; offset < EMEX64_LLBF_SIZE; offset += sizeof(erased))
    {
        if(!__E64LLBFWriteFile(fd, erased, sizeof(erased), offset))
        {
            (void)ftruncate(fd, 0);
            return false;
        }
    }
    if(fsync(fd) != 0)
    {
        (void)ftruncate(fd, 0);
        return false;
    }
    return true;
}

static Boolean __E64LLBFReadFlash(__E64LLBF llbf,
                                  UInt64 offset,
                                  void *buffer,
                                  size_t length)
{
    if(!__E64LLBFRange(offset, length, llbf->capacity))
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_OFFSET);
    }
    if(!__E64LLBFReadFile(__E64LLBFGetFD(llbf), buffer, length, offset))
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_FLASH_READ);
    }
    return true;
}

static Boolean __E64LLBFProgramFlash(__E64LLBF llbf,
                                     UInt64 offset,
                                     const UInt8 *bytes,
                                     size_t length)
{
    if(llbf->status & LLBF_STATUS_LOCKED)
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_LOCKED);
    }
    if(!__E64LLBFRange(offset, length, llbf->capacity))
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_OFFSET);
    }

    UInt8 old[EMEX64_LLBF_SECTOR_SIZE];
    for(size_t done = 0; done < length;)
    {
        size_t count = length - done;
        if(count > sizeof(old))
        {
            count = sizeof(old);
        }
        if(!__E64LLBFReadFlash(llbf, offset + done, old, count))
        {
            return false;
        }
        for(size_t i = 0; i < count; i++)
        {
            if((old[i] & bytes[done + i]) != bytes[done + i])
            {
                return __E64LLBFFail(llbf, LLBF_ERROR_NEEDS_ERASE);
            }
        }
        done += count;
    }
    if(!__E64LLBFWriteFile(__E64LLBFGetFD(llbf), bytes, length, offset))
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_FLASH_WRITE);
    }
    return true;
}

static Boolean __E64LLBFErase(__E64LLBF llbf)
{
    if(llbf->status & LLBF_STATUS_LOCKED)
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_LOCKED);
    }
    if(llbf->offset % llbf->eraseSize != 0 || !__E64LLBFRange(llbf->offset, llbf->eraseSize, llbf->capacity))
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_OFFSET);
    }
    UInt8 erased[EMEX64_LLBF_SECTOR_SIZE];
    memset(erased, 0xff, sizeof(erased));
    if(!__E64LLBFWriteFile(__E64LLBFGetFD(llbf), erased, sizeof(erased), llbf->offset))
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_FLASH_ERASE);
    }
    return true;
}

static UInt8 *__E64LLBFResolveDMA(__E64LLBF llbf)
{
    const struct E64LLBFDMARange *ranges[] = { &llbf->sram, &llbf->dram };
    for(size_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++)
    {
        const struct E64LLBFDMARange *range = ranges[i];
        if(range->bytes != NULL && llbf->dmaAddr >= range->base && __E64LLBFRange(llbf->dmaAddr - range->base, llbf->capacity, range->size))
        {
            return range->bytes + (size_t)(llbf->dmaAddr - range->base);
        }
    }
    return NULL;
}

static Boolean __E64LLBFTransfer(__E64LLBF llbf,
                                 Boolean program)
{
    if(program && (llbf->status & LLBF_STATUS_LOCKED))
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_LOCKED);
    }
    UInt8 *memory = __E64LLBFResolveDMA(llbf);
    if(memory == NULL)
    {
        UInt64 error = llbf->sram.bytes == NULL && llbf->dram.bytes == NULL ? LLBF_ERROR_DMA_UNMAPPED : LLBF_ERROR_DMA_RANGE;
        return __E64LLBFFail(llbf, error);
    }
    size_t length = (size_t)llbf->capacity;
    UInt8 *buffer = malloc(length);
    if(buffer == NULL)
    {
        return __E64LLBFFail(llbf, LLBF_ERROR_NO_MEMORY);
    }
    Boolean success;
    if(program)
    {
        memcpy(buffer, memory, length);
        success = __E64LLBFProgramFlash(llbf, 0, buffer, length);
    }
    else
    {
        success = __E64LLBFReadFlash(llbf, 0, buffer, length);
        if(success)
        {
            memcpy(memory, buffer, length);
        }
    }
    free(buffer);
    return success;
}

static void __E64LLBFCommand(__E64LLBF llbf,
                             UInt64 value)
{
    if(value == 0)
    {
        return;
    }
    if(value == LLBF_CTRL_CLEAR_ERROR)
    {
        llbf->error = 0;
        llbf->status &= ~LLBF_STATUS_ERROR;
        return;
    }
    if(llbf->status & LLBF_STATUS_BUSY)
    {
        __E64LLBFFail(llbf, LLBF_ERROR_BUSY);
        return;
    }
    if(llbf->status & LLBF_STATUS_ERROR)
    {
        return;
    }

    llbf->ctrl = value;
    llbf->status = (llbf->status & LLBF_STATUS_LOCKED) | LLBF_STATUS_BUSY;
    Boolean success = false;
    switch(value)
    {
        case LLBF_CTRL_READ:
            success = __E64LLBFTransfer(llbf, false);
            break;
        case LLBF_CTRL_WRITE:
            success = __E64LLBFTransfer(llbf, true);
            break;
        case LLBF_CTRL_ERASE:
            success = __E64LLBFErase(llbf);
            break;
        case LLBF_CTRL_LOCK:
            llbf->status |= LLBF_STATUS_LOCKED;
            success = true;
            break;
        case LLBF_CTRL_FLUSH:
            success = fsync(__E64LLBFGetFD(llbf)) == 0;
            if(!success)
            {
                __E64LLBFFail(llbf, LLBF_ERROR_FLASH_FLUSH);
            }
            break;
        default:
            __E64LLBFFail(llbf, LLBF_ERROR_COMMAND);
            break;
    }
    llbf->ctrl = 0;
    llbf->status &= ~LLBF_STATUS_BUSY;
    llbf->status |= LLBF_STATUS_READY;
    if(!success && llbf->error == 0)
    {
        __E64LLBFFail(llbf, LLBF_ERROR_COMMAND);
    }
}

static UInt64 __E64LLBFMMIORead(E64CoreRef core,
                                void *device,
                                UInt64 offset,
                                EFSize size)
{
    __E64LLBF llbf = (__E64LLBF)device;
    UInt64 value = 0;
    pthread_mutex_lock(&llbf->mutex);
    if(size != 8)
    {
        __E64LLBFFail(llbf, LLBF_ERROR_MMIO_ACCESS);
        goto out;
    }
    switch(offset)
    {
        case LLBF_REG_CTRL:
            value = llbf->ctrl;
            break;
        case LLBF_REG_STATUS:
            value = llbf->status;
            break;
        case LLBF_REG_ERROR:
            value = llbf->error;
            break;
        case LLBF_REG_CAPACITY:
            value = llbf->capacity;
            break;
        case LLBF_REG_OFFSET:
            value = llbf->offset;
            break;
        case LLBF_REG_ERASE_SIZE:
            value = llbf->eraseSize;
            break;
        case LLBF_REG_DMA_ADDR:
            value = llbf->dmaAddr;
            break;
        case LLBF_REG_DATA:
        {
            UInt64 raw;
            if((llbf->offset & 7ULL) != 0)
            {
                __E64LLBFFail(llbf, LLBF_ERROR_OFFSET);
                break;
            }
            if(!__E64LLBFReadFlash(llbf, llbf->offset, &raw, sizeof(raw)))
            {
                break;
            }
            value = EFEndianLEToHost64(raw);
            llbf->data = value;
            llbf->offset += sizeof(raw);
            break;
        }
        default:
            __E64LLBFFail(llbf, LLBF_ERROR_MMIO_ACCESS);
            break;
    }
out:
    pthread_mutex_unlock(&llbf->mutex);
    return value;
}

static void __E64LLBFMMIOWrite(E64CoreRef core,
                               void *device,
                               UInt64 offset,
                               UInt64 value,
                               EFSize size)
{
    __E64LLBF llbf = (__E64LLBF)device;
    pthread_mutex_lock(&llbf->mutex);
    if(size != 8)
    {
        __E64LLBFFail(llbf, LLBF_ERROR_MMIO_ACCESS);
        goto out;
    }
    switch(offset)
    {
        case LLBF_REG_CTRL:
            __E64LLBFCommand(llbf, value);
            break;
        case LLBF_REG_OFFSET:
            if(value > llbf->capacity || (value & 7ULL) != 0)
            {
                __E64LLBFFail(llbf, LLBF_ERROR_OFFSET);
                break;
            }
            llbf->offset = value;
            break;
        case LLBF_REG_DMA_ADDR:
            llbf->dmaAddr = value;
            break;
        case LLBF_REG_DATA:
        {
            UInt64 raw = EFEndianHostToLE64(value);
            if(llbf->status & LLBF_STATUS_ERROR)
            {
                break;
            }
            if((llbf->offset & 7ULL) != 0)
            {
                __E64LLBFFail(llbf, LLBF_ERROR_OFFSET);
                break;
            }
            if(!__E64LLBFProgramFlash(llbf, llbf->offset, (const UInt8 *)&raw, sizeof(raw)))
            {
                break;
            }
            llbf->data = value;
            llbf->offset += sizeof(raw);
            break;
        }
        default:
            __E64LLBFFail(llbf, LLBF_ERROR_MMIO_ACCESS);
            break;
    }
out:
    pthread_mutex_unlock(&llbf->mutex);
}

static void __E64LLBFDeinit(EFObjectRef ref)
{
    __E64LLBF llbf = (__E64LLBF)ref;
    if(llbf->persistentHandle != NULL)
    {
        (void)fsync(__E64LLBFGetFD(llbf));
        EFReleaseTry(llbf->persistentHandle);
    }
    if(llbf->mutexInitialized)
    {
        pthread_mutex_destroy(&llbf->mutex);
    }
}

static EFClassDefinitionV4 E64LLBFClass = {
    .header = {
        .version = 4,
        .typeID = kEFTypeIDNone,
        .name = EFSTR_FILESCOPE("E64LLBF"),
    },
    .init = NULL,
    .deinit = __E64LLBFDeinit,
    .equal = NULL,
    .hash = NULL,
    .copyDescription = NULL,
    .copyDebugDescription = NULL,
};

static void __E64LLBFRegisterClass(void)
{
    EFClassRegister(&E64LLBFClass);
}

EFTypeID E64LLBFGetTypeID(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, __E64LLBFRegisterClass);
    return E64LLBFClass.header.typeID;
}

E64LLBFRef E64LLBFCreate(EFAllocatorRef allocatorRef,
                         ETPersistentStoreRef persistentStore)
{
    if(persistentStore == NULL)
    {
        return NULL;
    }
    EFAUTOREL __E64LLBF llbf = (__E64LLBF)EFObjectCreate(allocatorRef, E64LLBFGetTypeID(), (EFIndex)sizeof(struct __E64LLBF));
    if(llbf == NULL)
    {
        return NULL;
    }

    llbf->persistentHandle = NULL;
    llbf->mutexInitialized = false;
    llbf->ctrl = 0;
    llbf->status = LLBF_STATUS_READY;
    llbf->error = 0;
    llbf->capacity = EMEX64_LLBF_SIZE;
    llbf->offset = 0;
    llbf->data = 0;
    llbf->eraseSize = EMEX64_LLBF_SECTOR_SIZE;
    llbf->dmaAddr = 0;
    llbf->sram = (struct E64LLBFDMARange){0};
    llbf->dram = (struct E64LLBFDMARange){0};
    if(pthread_mutex_init(&llbf->mutex, NULL) != 0)
    {
        return NULL;
    }
    llbf->mutexInitialized = true;

    EFAUTOREL EFFileRef file = ETPersistentStoreCreateFileForName(persistentStore, EFSTR("llbf"));
    if(file == NULL)
    {
        return NULL;
    }
    EFAUTOREL EFFileHandleRef handle = EFFileCopyFileHandle(allocatorRef, file);
    if(handle == NULL || !__E64LLBFInitializeFile(EFFileHandleGetFileDescriptor(handle)))
    {
        return NULL;
    }
    llbf->persistentHandle = EFAUTOTRANSFER(handle);
    return (E64LLBFRef)EFAUTOTRANSFER(llbf);
}

static void __E64LLBFReset(E64LLBFRef llbfRef)
{
    __E64LLBF llbf = (__E64LLBF)llbfRef;
    if(llbf == NULL)
    {
        return;
    }
    pthread_mutex_lock(&llbf->mutex);
    llbf->ctrl = 0;
    llbf->status = LLBF_STATUS_READY;
    llbf->error = 0;
    llbf->offset = 0;
    llbf->data = 0;
    llbf->dmaAddr = 0;
    pthread_mutex_unlock(&llbf->mutex);
}

E64MMIORegionRef E64LLBFCopyMMIORegion(EFAllocatorRef allocatorRef,
                                       E64LLBFRef llbfRef)
{
    if(llbfRef == NULL)
    {
        return NULL;
    }
    if(allocatorRef == NULL)
    {
        allocatorRef = EFGetAllocator(llbfRef);
    }
    return E64MMIORegionCreate(allocatorRef, EMEX64_LLBF_BASE, EMEX64_PAGE_SIZE, llbfRef, __E64LLBFMMIORead, __E64LLBFMMIOWrite, (E64MMIOResetFn)__E64LLBFReset);
}

Boolean E64LLBFSetDMARange(E64LLBFRef llbfRef,
                           void *bytes,
                           UInt64 physicalBase,
                           UInt64 size)
{
    __E64LLBF llbf = (__E64LLBF)llbfRef;
    if(llbf == NULL || bytes == NULL || size == 0 || size > SIZE_MAX || size > UINT64_MAX - physicalBase || physicalBase < LLBF_SRAM_START)
    {
        return false;
    }
    Boolean sram = physicalBase < LLBF_SRAM_END;
    if(sram && size > LLBF_SRAM_END - physicalBase)
    {
        return false;
    }
    pthread_mutex_lock(&llbf->mutex);
    struct E64LLBFDMARange *range = sram ? &llbf->sram : &llbf->dram;
    range->bytes = bytes;
    range->base = physicalBase;
    range->size = size;
    pthread_mutex_unlock(&llbf->mutex);
    return true;
}
