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
