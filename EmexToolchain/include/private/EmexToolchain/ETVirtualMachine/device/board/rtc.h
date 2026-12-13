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

#ifndef EMEX64VM_DEVICE_RTC_H
#define EMEX64VM_DEVICE_RTC_H

#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/Support/ETPersistentStore.h>
#include <EmexToolchain/ETVirtualMachine/device/base.h>

#define EMEX64_RTC_SIZE                 0x38

#define RTC_REG_SECONDS                 0x00
#define RTC_REG_MINUTES                 0x08
#define RTC_REG_HOURS                   0x10
#define RTC_REG_DAY                     0x18
#define RTC_REG_MONTH                   0x20
#define RTC_REG_YEAR                    0x28
#define RTC_REG_WEEKDAY                 0x30

#define EMEX64_NONCE_BYTES              32
#define EMEX64_NVRAM_BYTES              0x10000

#define NVRAM_REG_SIZE                  0x10000
#define NVRAM_REG_NONCE_CTRL            0x10008
#define NVRAM_REG_AP_NONCE              0x10010
#define NVRAM_REG_BOOT_NONCE            0x10030
#define NVRAM_REG_AP_NONCE_GENERATOR    0x10050

#define NVRAM_NONCE_GENERATE            1
#define NVRAM_NONCE_COMMIT              2

#define EMEX64_NVRAM_SIZE               0x10058

typedef struct emex64_nvram {
    UInt8 data[EMEX64_NVRAM_BYTES];
    int fd;
    UInt8 nonce[EMEX64_NONCE_BYTES];
    UInt8 boot_nonce[EMEX64_NONCE_BYTES];
    UInt64 nonce_status;
    UInt64 generator;
} emex64_nvram_t;

typedef struct __E64Core *E64CoreRef;

UInt64 emex64_rtc_read(E64CoreRef core, void *device, UInt64 offset, EFSize size);

emex64_nvram_t *emex64_nvram_alloc(ETPersistentStoreRef persistentStore);
void emex64_nvram_dealloc(emex64_nvram_t *nvram);
UInt64 emex64_nvram_read(E64CoreRef core, void *device, UInt64 offset, EFSize size);
void emex64_nvram_write(E64CoreRef core, void *device, UInt64 offset, UInt64 value, EFSize size);

#endif /* EMEX64VM_DEVICE_RTC_H */
