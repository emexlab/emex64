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
#include <EmexToolchain/Support/ETPersistentStore.h>

typedef struct __EFPersistentStore {
    EFObject header;
    EFStringRef path;
} *__EFPersistentStore;

static EFClassDefinitionV4 ETPersistentStoreClass = {
    .header = {
        .version = 4,
        .typeID = kEFTypeIDNone,
        .name = EFSTR_FILESCOPE("ETPersistentStore"),
    },
    .init = NULL,
    .deinit = NULL,
    .equal = NULL,
    .hash = NULL,
    .copyDescription = NULL,
    .copyDebugDescription = NULL,
};

static void __ETPersistentStoreRegisterClass(void)
{
    EFClassRegister(&ETPersistentStoreClass);
}

EFTypeID __ETPersistentStoreGetTypeID(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, __ETPersistentStoreRegisterClass);
    return ETPersistentStoreClass.header.typeID;
}

EFPersistentStoreRef ETPersistentStoreCreateAtPath(EFAllocatorRef allocator,
                                                   EFStringRef path)
{
    return NULL;
}

EFPersistentStoreRef ETPersistentStoreCreateInMemory(EFAllocatorRef allocator)
{
    return NULL;
}

EFFileRef ETPersistenStoreCreateFileForName(EFPersistentStoreRef store)
{
    return NULL;
}
