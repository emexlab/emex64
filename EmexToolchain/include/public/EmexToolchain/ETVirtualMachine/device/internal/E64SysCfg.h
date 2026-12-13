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

#ifndef E64SYSCFG_H
#define E64SYSCFG_H

#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/Support/ETPersistentStore.h>
#include <EmexToolchain/ETVirtualMachine/device/base.h>
#include <EmexToolchain/ETVirtualMachine/E64MMIOBus.h>
#ifdef ET_PRIVATE
#include <EmexToolchain/ETVirtualMachine/device/internal/__E64SysCfg.h>
#endif /* ET_PRIVATE */

#define EMEX64_SYSCFG_SIZE                  (EMEX64_PAGE_SIZE * 2)

/* RCFG (Read-Only Configuration (OTP)) */
#define EMEX64_SYSCFG_RCFG_REG_MVER         0x00
#define EMEX64_SYSCFG_RCFG_REG_ECID         0x08
#define EMEX64_SYSCFG_RCFG_REG_CPID         0x10
#define EMEX64_SYSCFG_RCFG_REG_BDID         0x18
#define EMEX64_SYSCFG_RCFG_REG_CPRO         0x20
#define EMEX64_SYSCFG_RCFG_REG_CSEC         0x28
#define EMEX64_SYSCFG_RCFG_REG_CEPO         0x30
#define EMEX64_SYSCFG_RCFG_REG_SDOM         0x38
#define EMEX64_SYSCFG_RCFG_REG_CPRV         0x40

/* WCFG (Writable Configuration) */
#define EMEX64_SYSCFG_WCFG_REG_LOCK         0x00
#define EMEX64_SYSCFG_WCFG_REG_SRNM         0x08
#define EMEX64_SYSCFG_WCFG_REG_OBSN         0x18
#define EMEX64_SYSCFG_WCFG_REG_MODL         0x38
#define EMEX64_SYSCFG_WCFG_REG_REGN         0x48
#define EMEX64_SYSCFG_WCFG_REG_BREV         0x50
#define EMEX64_SYSCFG_WCFG_REG_WMAC         0x58
#define EMEX64_SYSCFG_WCFG_REG_BMAC         0x60
#define EMEX64_SYSCFG_WCFG_REG_EMAC         0x68
#define EMEX64_SYSCFG_WCFG_REG_DCLR         0x70
#define EMEX64_SYSCFG_WCFG_REG_CSRL         0x78

/* RCFG Usual Values */
#define EMEX64_SYSCFG_CPRO_DEVELOPMENT      0x00
#define EMEX64_SYSCFG_CPRO_PRODUCTION       0x01
#define EMEX64_SYSCFG_CPRO_DEFAULT          EMEX64_SYSCFG_CPRO_PRODUCTION

#define EMEX64_SYSCFG_CSEC_ENFORCE_CS       (1ULL << 0)
#define EMEX64_SYSCFG_CSEC_ENFORCE_NONCE    (1ULL << 1)
/* hopefully I can imagine more later */
#define EMEX64_SYSCFG_CSEC_DEFAULT          (EMEX64_SYSCFG_CSEC_ENFORCE_CS | EMEX64_SYSCFG_CSEC_ENFORCE_NONCE)

#define EMEX64_SYSCFG_CEPO_DEFAULT          0x00
#define EMEX64_SYSCFG_SDOM_DEFAULT          0x00
#define EMEX64_SYSCFG_CPRV_DEFAULT          0x00

#define EMEX64_SYSCFG_MVER                  0x00    /* this is version 0 obviously */

typedef struct __E64SysCfg *E64SysCfgRef;

EFTypeID E64SysCfgGetTypeID(void);

E64SysCfgRef E64SysCfgCreate(EFAllocatorRef allocatorRef, ETPersistentStoreRef persistentStore);

/* fuck, the darwin DNA actually says this shall be E64SysCfgCreateMMIORegion */
E64MMIORegionRef E64SysCfgCopyMMIORegion(EFAllocatorRef allocatorRef, E64SysCfgRef sysCfgRef);

UInt64 E64SysCfgGetMappingVersion(void);

UInt64 E64SysCfgGetExclusiveChipIdentifier(E64SysCfgRef sysCfgRef);
void E64SysCfgSetExclusiveChipIdentifier(E64SysCfgRef sysCfgRef, UInt64 exclusiveChipIdentifier);

#endif /* E64SYSCFG_H */
