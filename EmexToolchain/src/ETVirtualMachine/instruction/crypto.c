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

#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/ETVirtualMachine/instruction/crypto.h>
#include <EmexToolchain/ETVirtualMachine/E64Machine.h>
#include <EmexToolchain/ETVirtualMachine/E64Memory.h>
#include <EmexToolchain/Support/likely.h>

/* helper */

static const uint64_t round_constants[24] = {
    0x0000000000000001ULL,
    0x0000000000008082ULL,
    0x800000000000808AULL,
    0x8000000080008000ULL,
    0x000000000000808BULL,
    0x0000000080000001ULL,
    0x8000000080008081ULL,
    0x8000000000008009ULL,
    0x000000000000008AULL,
    0x0000000000000088ULL,
    0x0000000080008009ULL,
    0x000000008000000AULL,
    0x000000008000808BULL,
    0x800000000000008BULL,
    0x8000000000008089ULL,
    0x8000000000008003ULL,
    0x8000000000008002ULL,
    0x8000000000000080ULL,
    0x000000000000800AULL,
    0x800000008000000AULL,
    0x8000000080008081ULL,
    0x8000000000008080ULL,
    0x0000000080000001ULL,
    0x8000000080008008ULL
};

static inline uint64_t rol(uint64_t v,
                           unsigned n)
{
#if __has_builtin(__builtin_rotateleft64)
    return __builtin_rotateleft64(v, n);
#else
    return (v << (n & 63)) | (v >> (-n & 63));
#endif /* __has_builtin(__builtin_rotateleft64) */
}

static inline void keccakf1600(uint64_t a[25])
{
    uint64_t b[25];
    uint64_t c0, c1, c2, c3, c4;
    uint64_t d0, d1, d2, d3, d4;

    for(unsigned round = 0; round < 24; round++)
    {
        /* Theta */
        c0 = a[0] ^ a[5] ^ a[10] ^ a[15] ^ a[20];
        c1 = a[1] ^ a[6] ^ a[11] ^ a[16] ^ a[21];
        c2 = a[2] ^ a[7] ^ a[12] ^ a[17] ^ a[22];
        c3 = a[3] ^ a[8] ^ a[13] ^ a[18] ^ a[23];
        c4 = a[4] ^ a[9] ^ a[14] ^ a[19] ^ a[24];

        d0 = c4 ^ rol(c1, 1);
        d1 = c0 ^ rol(c2, 1);
        d2 = c1 ^ rol(c3, 1);
        d3 = c2 ^ rol(c4, 1);
        d4 = c3 ^ rol(c0, 1);

        /* Combined Theta, Rho and Pi */
        b[0] = a[0] ^ d0;
        b[10] = rol(a[1] ^ d1, 1);
        b[20] = rol(a[2] ^ d2, 62);
        b[5] = rol(a[3] ^ d3, 28);
        b[15] = rol(a[4] ^ d4, 27);

        b[16] = rol(a[5] ^ d0, 36);
        b[1] = rol(a[6] ^ d1, 44);
        b[11] = rol(a[7] ^ d2, 6);
        b[21] = rol(a[8] ^ d3, 55);
        b[6] = rol(a[9] ^ d4, 20);

        b[7] = rol(a[10] ^ d0, 3);
        b[17] = rol(a[11] ^ d1, 10);
        b[2] = rol(a[12] ^ d2, 43);
        b[12] = rol(a[13] ^ d3, 25);
        b[22] = rol(a[14] ^ d4, 39);

        b[23] = rol(a[15] ^ d0, 41);
        b[8] = rol(a[16] ^ d1, 45);
        b[18] = rol(a[17] ^ d2, 15);
        b[3] = rol(a[18] ^ d3, 21);
        b[13] = rol(a[19] ^ d4, 8);

        b[14] = rol(a[20] ^ d0, 18);
        b[24] = rol(a[21] ^ d1, 2);
        b[9] = rol(a[22] ^ d2, 61);
        b[19] = rol(a[23] ^ d3, 56);
        b[4] = rol(a[24] ^ d4, 14);

        /* Chi */
        for(unsigned i = 0; i < 25; i += 5)
        {
            a[i + 0] = b[i + 0] ^ (~b[i + 1] & b[i + 2]);
            a[i + 1] = b[i + 1] ^ (~b[i + 2] & b[i + 3]);
            a[i + 2] = b[i + 2] ^ (~b[i + 3] & b[i + 4]);
            a[i + 3] = b[i + 3] ^ (~b[i + 4] & b[i + 0]);
            a[i + 4] = b[i + 4] ^ (~b[i + 0] & b[i + 1]);
        }

        /* Iota */
        a[0] ^= round_constants[round];
    }
}

/* opcode implementations */

void E64KECCAKF1600(__E64Core core)
{
    UInt64 addr = *(core->op.param[0]);
    UInt64 state[25];

    if(unlikely(!__E64MemoryCoreCopyIn(core->machine->memory, core, (UInt8*)state, addr, sizeof(state), kE64MemoryActionTypeRead)))
    {
        return;
    }

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    for(unsigned i = 0; i < 25; i++)
    {
        state[i] = __builtin_bswap64(state[i]);
    }
#endif

    keccakf1600(state);

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    for(unsigned i = 0; i < 25; i++)
    {
        state[i] = __builtin_bswap64(state[i]);
    }
#endif

    if(unlikely(!__E64MemoryCoreCopyOut(core->machine->memory, core, addr, (UInt8*)state, sizeof(state))))
    {
        return;
    }
}
