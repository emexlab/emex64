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

static UInt64 __E64SysCfgMMIORead(E64CoreRef core,
                                  void *device,
                                  UInt64 offset,
                                  EFSize size)
{
    __E64SysCfg sysCfg = (__E64SysCfg)device;
    return 0;
}

static void __E64SysCfgMMIOWrite(E64CoreRef core,
                                 void *device,
                                 UInt64 offset,
                                 UInt64 value,
                                 EFSize size)
{
    __E64SysCfg sysCfg = (__E64SysCfg)device;
}

static EFClassDefinitionV4 E64SysCfgClass = {
    .header = {
        .version = 4,
        .typeID = kEFTypeIDNone,
        .name = EFSTR_FILESCOPE("E64SysCfg"),
    },
    .init = NULL,
    .deinit = NULL,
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

E64SysCfgRef E64SysCfgCreate(EFAllocatorRef allocatorRef)
{
    __E64SysCfg sysCfg = (__E64SysCfg)EFObjectCreate(allocatorRef, E64SysCfgGetTypeID(), (EFIndex)sizeof(struct __E64SysCfg));
    if(sysCfg == NULL)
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

    return (E64SysCfgRef)sysCfg;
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
