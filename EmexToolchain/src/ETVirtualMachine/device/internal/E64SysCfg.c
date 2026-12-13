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

#include <pthread.h>
#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/E64SysCfg.h>
#include <EmexToolchain/ETVirtualMachine/E64Machine.h>
#include <EmexToolchain/ETVirtualMachine/E64Core.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

static void __E64SysCfgPersistRegister(__E64SysCfg sysCfg,
                                       UInt64 offset,
                                       UInt64 value)
{
    if(sysCfg->persistentHandle == NULL)
    {
        return;
    }

    int fd = EFFileHandleGetFileDescriptor(sysCfg->persistentHandle);
    UInt64 raw = EFEndianHostToLE64(value);
    if(pwrite(fd, &raw, sizeof(raw), (off_t)offset) != sizeof(raw))
    {
        fprintf(stderr, "emex64vm: SysCfg persistence failed\n");
    }
}

static Boolean __E64SysCfgRestoreRegister(int fd,
                                          UInt64 offset,
                                          UInt64 *value)
{
    UInt64 raw;
    ssize_t result = pread(fd, &raw, sizeof(raw), (off_t)offset);

    if(result == 0)
    {
        raw = EFEndianHostToLE64(*value);
        return pwrite(fd, &raw, sizeof(raw), (off_t)offset) == sizeof(raw);
    }

    if(result != sizeof(raw))
    {
        return false;
    }

    *value = EFEndianLEToHost64(raw);
    return true;
}

static UInt64 __E64SysCfgMMIORead(E64CoreRef core,
                                  void *device,
                                  UInt64 offset,
                                  EFSize size)
{
    __E64SysCfg sysCfg = (__E64SysCfg)device;

    /*
     * read-only chills on the first page
     * for the writable one we need more
     * math.
     */
    switch(offset)
    {
        /* read-only config */
        case EMEX64_SYSCFG_RCFG_REG_MVER:
            return 0;   /* this is the VM's info */
        case EMEX64_SYSCFG_RCFG_REG_ECID:
            return sysCfg->rcfg.exclusiveChipIdentifier;
        case EMEX64_SYSCFG_RCFG_REG_CPID:
            return sysCfg->rcfg.chipIdentifier;
        case EMEX64_SYSCFG_RCFG_REG_BDID:
            return sysCfg->rcfg.boardIdentifier;
        case EMEX64_SYSCFG_RCFG_REG_CPRO:
            return sysCfg->rcfg.chipProductionType;
        case EMEX64_SYSCFG_RCFG_REG_CSEC:
            return sysCfg->rcfg.chipSecureBootEnforcement;
        case EMEX64_SYSCFG_RCFG_REG_CEPO:
            return sysCfg->rcfg.chipEpoch;
        case EMEX64_SYSCFG_RCFG_REG_SDOM:
            return sysCfg->rcfg.securityDomain;
        case EMEX64_SYSCFG_RCFG_REG_CPRV:
            return sysCfg->rcfg.chipRevision;

        /* writable config */
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_LOCK:
            return sysCfg->wcfg.locked;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_SRNM:
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_SRNM + 8):
            return sysCfg->wcfg.serialNumber[(offset - (EMEX64_SYSCFG_WCFG_REG_SRNM + EMEX64_PAGE_SIZE)) / 8];
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_OBSN:
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_OBSN + 8):
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_OBSN + 16):
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_OBSN + 24):
            return sysCfg->wcfg.openBoardSerialNumber[(offset - (EMEX64_SYSCFG_WCFG_REG_OBSN + EMEX64_PAGE_SIZE)) / 8];
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_MODL:
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_MODL + 8):
            return sysCfg->wcfg.hardwareModel[(offset - (EMEX64_SYSCFG_WCFG_REG_MODL + EMEX64_PAGE_SIZE)) / 8];
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_REGN:
            return sysCfg->wcfg.regionCode;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_BREV:
            return sysCfg->wcfg.openBoardRevision;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_WMAC:
            return sysCfg->wcfg.wirelessMac;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_BMAC:
            return sysCfg->wcfg.bluetoothMac;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_EMAC:
            return sysCfg->wcfg.ethernetMac;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_DCLR:
            return sysCfg->wcfg.bezelColor;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_CSRL:
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_CSRL + 8):
            return sysCfg->wcfg.componentSerials[(offset - (EMEX64_SYSCFG_WCFG_REG_CSRL + EMEX64_PAGE_SIZE)) / 8];

        /* neither */
        default:
            return 0;
    }
}

static void __E64SysCfgMMIOWrite(E64CoreRef core,
                                 void *device,
                                 UInt64 offset,
                                 UInt64 value,
                                 EFSize size)
{
    __E64SysCfg sysCfg = (__E64SysCfg)device;

    if(sysCfg->wcfg.locked)
    {
        /* it is locked */
        return;
    }

    /* the same math but for writing */
    switch(offset)
    {
        /* writable config */
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_LOCK:
            sysCfg->wcfg.locked = (value != 0);
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_SRNM:
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_SRNM + 8):
            sysCfg->wcfg.serialNumber[(offset - (EMEX64_SYSCFG_WCFG_REG_SRNM + EMEX64_PAGE_SIZE)) / 8] = value;
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_OBSN:
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_OBSN + 8):
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_OBSN + 16):
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_OBSN + 24):
            sysCfg->wcfg.openBoardSerialNumber[(offset - (EMEX64_SYSCFG_WCFG_REG_OBSN + EMEX64_PAGE_SIZE)) / 8] = value;
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_MODL:
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_MODL + 8):
            sysCfg->wcfg.hardwareModel[(offset - (EMEX64_SYSCFG_WCFG_REG_MODL + EMEX64_PAGE_SIZE)) / 8] = value;
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_REGN:
            sysCfg->wcfg.regionCode = value;
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_BREV:
            sysCfg->wcfg.openBoardRevision = value;
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_WMAC:
            sysCfg->wcfg.wirelessMac = value;
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_BMAC:
            sysCfg->wcfg.bluetoothMac = value;
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_EMAC:
            sysCfg->wcfg.ethernetMac = value;
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_DCLR:
            sysCfg->wcfg.bezelColor = value;
            break;
        case EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_CSRL:
        case EMEX64_PAGE_SIZE + (EMEX64_SYSCFG_WCFG_REG_CSRL + 8):
            sysCfg->wcfg.componentSerials[(offset - (EMEX64_SYSCFG_WCFG_REG_CSRL + EMEX64_PAGE_SIZE)) / 8] = value;
            break;

        /* neither */
        default:
            return;
    }

    /* commiting the written configuration */
    __E64SysCfgPersistRegister(sysCfg, offset, __E64SysCfgMMIORead(core, sysCfg, offset, 8));
}

static void __E64SysCfgDeinit(EFObjectRef ref)
{
    __E64SysCfg sysCfg = (__E64SysCfg)ref;
    EFReleaseTry(sysCfg->persistentHandle);
}

static EFClassDefinitionV4 E64SysCfgClass = {
    .header = {
        .version = 4,
        .typeID = kEFTypeIDNone,
        .name = EFSTR_FILESCOPE("E64SysCfg"),
    },
    .init = NULL,
    .deinit = __E64SysCfgDeinit,
    .equal = NULL,
    .hash = NULL,
    .copyDescription = NULL,
    .copyDebugDescription = NULL,
};

static void __E64SysCfgRegisterClass(void)
{
    EFClassRegister(&E64SysCfgClass);
}

EFTypeID E64SysCfgGetTypeID(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, __E64SysCfgRegisterClass);
    return E64SysCfgClass.header.typeID;
}

E64SysCfgRef E64SysCfgCreate(EFAllocatorRef allocatorRef,
                             ETPersistentStoreRef persistentStore)
{
    EFAUTOREL __E64SysCfg sysCfg = (__E64SysCfg)EFObjectCreate(allocatorRef, E64SysCfgGetTypeID(), (EFIndex)sizeof(struct __E64SysCfg));
    if(sysCfg == NULL || persistentStore == NULL)
    {
        return NULL;
    }

    /* setting default rcfg */
    sysCfg->rcfg.exclusiveChipIdentifier = 0x0;
    sysCfg->rcfg.chipIdentifier = E64VM_CPU_MODEL;
    sysCfg->rcfg.boardIdentifier = 0x0;
    sysCfg->rcfg.chipProductionType = EMEX64_SYSCFG_CPRO_DEFAULT;
    sysCfg->rcfg.chipSecureBootEnforcement = EMEX64_SYSCFG_CSEC_DEFAULT;
    sysCfg->rcfg.chipEpoch = EMEX64_SYSCFG_CEPO_DEFAULT;
    sysCfg->rcfg.securityDomain = EMEX64_SYSCFG_SDOM_DEFAULT;
    sysCfg->rcfg.chipRevision = EMEX64_SYSCFG_CPRV_DEFAULT;

    EFAUTOREL EFFileRef file = ETPersistentStoreCreateFileForName(persistentStore, EFSTR("syscfg"));
    if(file == NULL)
    {
        return NULL;
    }

    EFAUTOREL EFFileHandleRef handle = EFFileCopyFileHandle(allocatorRef, file);
    if(handle == NULL)
    {
        return NULL;
    }

    int fd = EFFileHandleGetFileDescriptor(handle);

    for(UInt64 offset = EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_SRNM; offset <= EMEX64_PAGE_SIZE + EMEX64_SYSCFG_WCFG_REG_CSRL + 8; offset += 8)
    {
        UInt64 value = 0;
        if(!__E64SysCfgRestoreRegister(fd, offset, &value))
        {
            return NULL;
        }
        __E64SysCfgMMIOWrite(NULL, sysCfg, offset, value, 8);
    }

    sysCfg->persistentHandle = EFAUTOTRANSFER(handle);

    return (E64SysCfgRef)EFAUTOTRANSFER(sysCfg);
}

void __E64SysCfgReset(E64SysCfgRef sysCfgRef)
{
    __E64SysCfg sysCfg = (__E64SysCfg)sysCfgRef;
    if(sysCfg == NULL)
    {
        return;
    }

    /* it is unlocked again! */
    sysCfg->wcfg.locked = false;
}

E64MMIORegionRef E64SysCfgCopyMMIORegion(EFAllocatorRef allocatorRef,
                                         E64SysCfgRef sysCfgRef)
{
    if(sysCfgRef == NULL)
    {
        return NULL;
    }

    if(allocatorRef == NULL)
    {
        allocatorRef = EFGetAllocator(sysCfgRef);
    }

    return E64MMIORegionCreate(allocatorRef, EMEX64_SYSCFG_BASE, EMEX64_SYSCFG_SIZE, sysCfgRef, __E64SysCfgMMIORead, __E64SysCfgMMIOWrite, (E64MMIOResetFn)__E64SysCfgReset);
}

UInt64 E64SysCfgGetMappingVersion(void)
{
    return EMEX64_SYSCFG_MVER;
}

UInt64 E64SysCfgGetExclusiveChipIdentifier(E64SysCfgRef sysCfgRef)
{
    __E64SysCfg sysCfg = (__E64SysCfg)sysCfgRef;
    if(sysCfg == NULL)
    {
        return 0;
    }

    return sysCfg->rcfg.exclusiveChipIdentifier;
}

void E64SysCfgSetExclusiveChipIdentifier(E64SysCfgRef sysCfgRef,
                                         UInt64 exclusiveChipIdentifier)
{
    __E64SysCfg sysCfg = (__E64SysCfg)sysCfgRef;
    if(sysCfg == NULL)
    {
        return;
    }

    sysCfg->rcfg.exclusiveChipIdentifier = exclusiveChipIdentifier;
}
