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

#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/stat.h>
#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/ETVirtualMachine/device/board/rtc.h>

#define EMEX64_GENERATOR_OFFSET (EMEX64_NVRAM_BYTES + EMEX64_NONCE_BYTES * 2)

static UInt64 sha384_rotr(UInt64 x,
                          unsigned int n)
{
    return (x >> n) | (x << (64 - n));
}

static void emex64_derive_apnonce(UInt64 generator,
                                  UInt8 *out,
                                  size_t out_len)
{
    static const UInt64 k[80] = {
        0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
        0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
        0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
        0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
        0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
        0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
        0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
        0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
        0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
        0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
        0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
        0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
        0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
        0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
        0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
        0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
        0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
        0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
        0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
        0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL
    };

    UInt64 h[8] = {
        0xcbbb9d5dc1059ed8ULL, 0x629a292a367cd507ULL,
        0x9159015a3070dd17ULL, 0x152fecd8f70e5939ULL,
        0x67332667ffc00b31ULL, 0x8eb44a8768581511ULL,
        0xdb0c2e0d64f98fa7ULL, 0x47b5481dbefa4fa4ULL
    };

    UInt8 block[128] = { 0 };
    for(int i = 0; i < 8; i++)
    {
        block[i] = (UInt8)(generator >> (8 * i));
    }
    block[8] = 0x80;
    block[127] = 0x40;

    UInt64 w[80];
    for(int i = 0; i < 16; i++)
    {
        w[i] = ((UInt64)block[i * 8 + 0] << 56) |
               ((UInt64)block[i * 8 + 1] << 48) |
               ((UInt64)block[i * 8 + 2] << 40) |
               ((UInt64)block[i * 8 + 3] << 32) |
               ((UInt64)block[i * 8 + 4] << 24) |
               ((UInt64)block[i * 8 + 5] << 16) |
               ((UInt64)block[i * 8 + 6] << 8)  |
               ((UInt64)block[i * 8 + 7]);
    }
    for(int i = 16; i < 80; i++)
    {
        UInt64 s0 = sha384_rotr(w[i - 15], 1) ^ sha384_rotr(w[i - 15], 8) ^ (w[i - 15] >> 7);
        UInt64 s1 = sha384_rotr(w[i - 2], 19) ^ sha384_rotr(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    UInt64 a = h[0], b = h[1], c = h[2], d = h[3];
    UInt64 e = h[4], f = h[5], g = h[6], hh = h[7];

    for(int i = 0; i < 80; i++)
    {
        UInt64 S1 = sha384_rotr(e, 14) ^ sha384_rotr(e, 18) ^ sha384_rotr(e, 41);
        UInt64 ch = (e & f) ^ ((~e) & g);
        UInt64 t1 = hh + S1 + ch + k[i] + w[i];
        UInt64 S0 = sha384_rotr(a, 28) ^ sha384_rotr(a, 34) ^ sha384_rotr(a, 39);
        UInt64 maj = (a & b) ^ (a & c) ^ (b & c);
        UInt64 t2 = S0 + maj;

        hh = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f;

    UInt8 digest[48];
    for(int i = 0; i < 6; i++)
    {
        for(int j = 0; j < 8; j++)
        {
            digest[i * 8 + j] = (UInt8)(h[i] >> (56 - 8 * j));
        }
    }

    memset(out, 0, out_len);
    memcpy(out, digest, out_len < sizeof(digest) ? out_len : sizeof(digest));
}

UInt64 emex64_rtc_read(E64CoreRef core,
                       void *device,
                       UInt64 offset,
                       EFSize size)
{
    time_t now = time(NULL);
    struct tm *t = localtime(&now);

    switch(offset)
    {
        case RTC_REG_SECONDS:
            return t->tm_sec;
        case RTC_REG_MINUTES:
            return t->tm_min;
        case RTC_REG_HOURS:
            return t->tm_hour;
        case RTC_REG_DAY:
            return t->tm_mday;
        case RTC_REG_MONTH:
            return t->tm_mon + 1;
        case RTC_REG_YEAR:
            return (UInt64)((t->tm_year + 1900) % 100);
        case RTC_REG_WEEKDAY:
            return t->tm_wday;
        default:
            return 0;
    }
}

static int emex64_nvram_generate_nonce(emex64_nvram_t *nvram)
{
    UInt8 nonce[EMEX64_NONCE_BYTES];

    emex64_derive_apnonce(nvram->generator, nonce, sizeof(nonce));
    if(nvram->fd >= 0)
    {
        if(pwrite(nvram->fd, nonce, sizeof(nonce), EMEX64_NVRAM_BYTES) != sizeof(nonce))
        {
            fprintf(stderr, "emex64vm: nonce persistence failed\n");
            return -1;
        }
    }

    memcpy(nvram->nonce, nonce, sizeof(nonce));
    return 0;
}

static int emex64_nvram_commit_nonce(emex64_nvram_t *nvram)
{
    if(nvram->fd < 0)
    {
        return -1;
    }

    if(pwrite(nvram->fd, nvram->nonce, EMEX64_NONCE_BYTES, EMEX64_NVRAM_BYTES + EMEX64_NONCE_BYTES) != EMEX64_NONCE_BYTES)
    {
        return -1;
    }

    if(fsync(nvram->fd) != 0)
    {
        return -1;
    }

    memcpy(nvram->boot_nonce, nvram->nonce, EMEX64_NONCE_BYTES);
    return 0;
}

emex64_nvram_t *emex64_nvram_alloc(ETPersistentStoreRef persistentStore)
{
    if(persistentStore == NULL)
    {
        return NULL;
    }

    EFAUTOREL EFFileRef file = ETPersistentStoreCreateFileForName(persistentStore, EFSTR("nvram"));
    if(file == NULL)
    {
        return NULL;
    }

    EFAUTOREL EFFileHandleRef handle = EFFileCopyFileHandle(EFGetAllocator(persistentStore), file);
    if(handle == NULL)
    {
        return NULL;
    }

    emex64_nvram_t *nvram = calloc(1, sizeof(emex64_nvram_t));
    if(nvram == NULL)
    {
        return NULL;
    }

    nvram->fd = dup(EFFileHandleGetFileDescriptor(handle));
    if(nvram->fd < 0)
    {
        goto fail;
    }

    /* extend the file if needed, without discarding existing data */
    const off_t requiredSize = EMEX64_GENERATOR_OFFSET + sizeof(UInt64);
    struct stat status;
    if(fstat(nvram->fd, &status) != 0)
    {
        goto fail;
    }

    if(status.st_size < requiredSize && ftruncate(nvram->fd, requiredSize) != 0)
    {
        goto fail;
    }

    /* restore persistent state */
    if(pread(nvram->fd, nvram->data, EMEX64_NVRAM_BYTES, 0) != EMEX64_NVRAM_BYTES ||
       pread(nvram->fd, nvram->nonce, EMEX64_NONCE_BYTES, EMEX64_NVRAM_BYTES) != EMEX64_NONCE_BYTES ||
       pread(nvram->fd, nvram->boot_nonce, EMEX64_NONCE_BYTES, EMEX64_NVRAM_BYTES + EMEX64_NONCE_BYTES) != EMEX64_NONCE_BYTES ||
       pread(nvram->fd, &nvram->generator, sizeof(nvram->generator), EMEX64_GENERATOR_OFFSET) != sizeof(nvram->generator))
    {
        goto fail;
    }

    UInt8 empty_nonce[EMEX64_NONCE_BYTES] = {0};
    if(memcmp(nvram->nonce, empty_nonce, EMEX64_NONCE_BYTES) == 0)
    {
        if(emex64_nvram_generate_nonce(nvram) != 0)
        {
            goto fail;
        }
    }

    return nvram;

fail:
    fprintf(stderr, "emex64vm: failed to initialize NVRAM\n");
    emex64_nvram_dealloc(nvram);
    return NULL;
}

void emex64_nvram_dealloc(emex64_nvram_t *nvram)
{
    if(nvram->fd >= 0)
    {
        close(nvram->fd);
    }
    free(nvram);
}

/* little endian in the file too, whatever the host is (the MMIO bus lock is held) */
UInt64 emex64_nvram_read(E64CoreRef core,
                         void *device,
                         UInt64 offset,
                         EFSize size)
{
    emex64_nvram_t *nvram = device;
    const UInt8 *data;
    UInt64 index;

    if(offset == NVRAM_REG_AP_NONCE_GENERATOR)
    {
        return nvram->generator;
    }

    if(offset == NVRAM_REG_NONCE_CTRL)
    {
        return nvram->nonce_status;
    }

    if(offset == NVRAM_REG_SIZE)
    {
        return EMEX64_NVRAM_BYTES;
    }

    if(offset >= NVRAM_REG_AP_NONCE && offset < NVRAM_REG_AP_NONCE + EMEX64_NONCE_BYTES && (offset & 7) == 0)
    {
        data = nvram->nonce;
        index = offset - NVRAM_REG_AP_NONCE;
    }
    else if(offset >= NVRAM_REG_BOOT_NONCE && offset < NVRAM_REG_BOOT_NONCE + EMEX64_NONCE_BYTES && (offset & 7) == 0)
    {
        data = nvram->boot_nonce;
        index = offset - NVRAM_REG_BOOT_NONCE;
    }
    else
    {
        if(offset > EMEX64_NVRAM_BYTES - 8)
        {
            return 0;
        }

        data = nvram->data;
        index = offset;
    }

    UInt64 value = 0;
    for(int i = 0; i < 8; i++)
    {
        value |= (UInt64)data[index + i] << (8 * i);
    }

    return value;
}

void emex64_nvram_write(E64CoreRef core,
                        void *device,
                        UInt64 offset,
                        UInt64 value,
                        EFSize size)
{
    emex64_nvram_t *nvram = device;

    if(offset == NVRAM_REG_AP_NONCE_GENERATOR)
    {
        nvram->generator = value;
        if(nvram->fd >= 0 && pwrite(nvram->fd, &nvram->generator, 8, EMEX64_NVRAM_BYTES + EMEX64_NONCE_BYTES * 2) != 8)
        {
            fprintf(stderr, "emex64vm: writing the NVRAM file failed\n");
        }
        return;
    }

    if(offset == NVRAM_REG_NONCE_CTRL)
    {
        switch(value)
        {
            case NVRAM_NONCE_GENERATE:
                nvram->nonce_status = emex64_nvram_generate_nonce(nvram) != 0;
                break;
            case NVRAM_NONCE_COMMIT:
                nvram->nonce_status = emex64_nvram_commit_nonce(nvram) != 0;
                break;
            default:
                nvram->nonce_status = 1;
                break;
        }
        return;
    }

    if(offset > EMEX64_NVRAM_BYTES - 8)
    {
        return;
    }

    for(int i = 0; i < 8; i++)
    {
        nvram->data[offset + i] = (UInt8)(value >> (8 * i));
    }
    if(nvram->fd >= 0 && pwrite(nvram->fd, &nvram->data[offset], 8, (off_t)offset) != 8)
    {
        fprintf(stderr, "emex64vm: writing the NVRAM file failed\n");
    }
}
