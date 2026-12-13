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

#include <sys/stat.h>
#include <sys/types.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <EmexToolchain/Support/ETPersistentStore.h>

static int mkdir_if_needed(const char *path,
                           mode_t mode)
{
    if(mkdir(path, mode) == 0)
    {
        return 0;
    }

    if(errno != EEXIST)
    {
        return -1;
    }

    struct stat st;
    if(stat(path, &st) != 0)
    {
        return -1;
    }

    if(!S_ISDIR(st.st_mode))
    {
        errno = ENOTDIR;
        return -1;
    }

    return 0;
}

int mkdir_p(const char *path,
            mode_t mode)
{
    if(path == NULL || *path == '\0')
    {
        errno = EINVAL;
        return -1;
    }

    char *buf = strdup(path);
    if(buf == NULL)
    {
        return -1;
    }

    for(char *p = buf + 1; *p != '\0'; p++)
    {
        if(*p != '/')
        {
            continue;
        }
        *p = '\0';
        if(mkdir_if_needed(buf, mode) != 0)
        {
            goto fail;
        }
        *p = '/';
    }

    if(mkdir_if_needed(buf, mode) != 0)
    {
        goto fail;
    }

    free(buf);
    return 0;

fail:
    {
        int saved_errno = errno;
        free(buf);
        errno = saved_errno;
        return -1;
    }
}

typedef struct __ETPersistentStore {
    EFObject header;
    EFStringRef path;
} *__ETPersistentStore;

static void __ETPersistentStoreDeinit(EFObjectRef ref)
{
    __ETPersistentStore store = (__ETPersistentStore)ref;
    EFReleaseTry(store->path);
}

static EFClassDefinitionV4 ETPersistentStoreClass = {
    .header = {
        .version = 4,
        .typeID = kEFTypeIDNone,
        .name = EFSTR_FILESCOPE("ETPersistentStore"),
    },
    .init = NULL,
    .deinit = __ETPersistentStoreDeinit,
    .equal = NULL,
    .hash = NULL,
    .copyDescription = NULL,
    .copyDebugDescription = NULL,
};

static void __ETPersistentStoreRegisterClass(void)
{
    EFClassRegister(&ETPersistentStoreClass);
}

EFTypeID ETPersistentStoreGetTypeID(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, __ETPersistentStoreRegisterClass);
    return ETPersistentStoreClass.header.typeID;
}

ETPersistentStoreRef ETPersistentStoreCreateAtPath(EFAllocatorRef allocator,
                                                   EFStringRef path)
{
    if(path == NULL)
    {
        goto fail_safe;
    }

    if(mkdir_p(EFStringGetCStringPtr(path, kEFStringEncodingUTF8), 0770) != 0)
    {
        goto fail_safe;
    }

    __ETPersistentStore persistentStore = EFObjectCreate(allocator, ETPersistentStoreGetTypeID(), (EFIndex)sizeof(struct __ETPersistentStore));
    if(persistentStore == NULL)
    {
        /* out of memory this time x3 */
        return NULL;
    }

    persistentStore->path = EFRetain(path);
    if(persistentStore->path == NULL)
    {
        /* and out of memory again folks */
        EFRelease(persistentStore);
        return NULL;
    }

    return (ETPersistentStoreRef)persistentStore;

fail_safe:
    /* some would have expected I would return NULL lmfao */
    return ETPersistentStoreCreateInMemory(allocator);
}

ETPersistentStoreRef ETPersistentStoreCreateInMemory(EFAllocatorRef allocator)
{
    return (ETPersistentStoreRef)EFObjectCreate(allocator, ETPersistentStoreGetTypeID(), (EFIndex)sizeof(struct __ETPersistentStore));
}

EFFileRef ETPersistentStoreCreateFileForName(ETPersistentStoreRef store,
                                             EFStringRef name)
{
    __ETPersistentStore persistentStore = (__ETPersistentStore)store;
    if(persistentStore == NULL)
    {
        return NULL;
    }

    EFAllocatorRef allocator = EFGetAllocator(store);
    if(persistentStore->path == NULL)
    {
        EFAUTOREL EFURLRef fakeURL = EFURLCreateWithString(allocator, EFSTR("/IMAGINATION"));   /* like the SpongeBob meme */
        return EFFileCreateUnsavedWithString(allocator, EFFilePolicyInNoCreate, fakeURL, EFSTR(""));
    }

    EFAUTOREL EFURLRef url = EFURLCreateWithString(allocator, persistentStore->path);
    if(url == NULL)
    {
        return NULL;
    }

    EFAUTOREL EFURLRef fullURL = EFURLCreateByAppendingPathComponent(allocator, url, name);
    if(fullURL == NULL)
    {
        return NULL;
    }

    return EFFileCreateWithURL(allocator, EFFilePolicyGeneric, fullURL);
}
