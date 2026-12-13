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

#ifndef __E64SYSCFG_H
#define __E64SYSCFG_H

#include <EmexFoundation/EmexFoundation.h>

typedef struct __E64SysCfg {
    EFObject header;

    /*
     * later has to be stored in the NVRAM file
     * (meaning all of this)
     *
     * we need a new file like a state file for
     * all MMIO devices that wanna store mutable
     * persistent data. We tag memory structures
     * in that file to give each device a mapping
     * to persistent data, on CPU reset we then
     * explicitly flush it, and on CPU reset with
     * power off.
     */
    
    struct {
        UInt64 exclusiveChipIdentifier;
        UInt64 chipIdentifier;
        UInt64 boardIdentifier;
        UInt64 chipProductionType;
        UInt64 chipSecureBootEnforcement;
        UInt64 chipEpoch;
        UInt64 securityDomain;
        UInt64 chipRevision;
    } rcfg;

    struct {
        Boolean locked;
        UInt64 serialNumber[2];
        UInt64 openBoardSerialNumber[4];
        UInt64 hardwareModel[2];
        UInt64 regionCode;
        UInt64 openBoardRevision;
        UInt64 wirelessMac;
        UInt64 bluetoothMac;
        UInt64 ethernetMac;
        UInt64 bezelColor;
        UInt64 componentSerials[2];
    } wcfg;
} *__E64SysCfg;

#endif /* __E64SYSCFG_H */
