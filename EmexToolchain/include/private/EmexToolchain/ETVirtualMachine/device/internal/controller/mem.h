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

#ifndef EMEX64VM_DEVICE_MC_H
#define EMEX64VM_DEVICE_MC_H

#include <EmexFoundation/EmexFoundation.h>
#include <EmexToolchain/ETVirtualMachine/device/base.h>

#define EMEX64_MC_SIZE              0x20

#define EMEX64_MC_REG_SIZE          0x00
#define EMEX64_MC_REG_KTRR_SIZE     0x08
#define EMEX64_MC_REG_KTRR_LOCKED   0x10
#define EMEX64_MC_REG_KTRR_BASE     0x18

#define EMEX64_MC_REG_DRAM_BASE     0x20
#define EMEX64_MC_REG_DRAM_CTRL     0x28
#define EMEX64_MC_REG_DRAM_STATUS   0x30
#define EMEX64_MC_REG_DRAM_TIMING   0x38
#define EMEX64_MC_REG_DRAM_PATTERN  0x40
#define EMEX64_MC_REG_DRAM_EYE      0x48
#define EMEX64_MC_REG_DRAM_LOCK     0x50

#define EMEX64_MC_CTRL_PWR_EN       (1ULL << 0)
#define EMEX64_MC_CTRL_PLL_EN       (1ULL << 1)
#define EMEX64_MC_CTRL_ZQ_CAL       (1ULL << 2)
#define EMEX64_MC_CTRL_EYE_TRAIN    (1ULL << 3)
#define EMEX64_MC_CTRL_DRAM_EN      (1ULL << 4)

#define EMEX64_MC_STAT_PWR_OK       (1ULL << 0)
#define EMEX64_MC_STAT_PLL_LOCKED   (1ULL << 1)
#define EMEX64_MC_STAT_ZQ_DONE      (1ULL << 2)
#define EMEX64_MC_STAT_TRAIN_DONE   (1ULL << 3)
#define EMEX64_MC_STAT_READY        (1ULL << 4)

#define EMEX64_MC_ERR_SHIFT         8
#define EMEX64_MC_ERR_MASK          (0xFFULL << EMEX64_MC_ERR_SHIFT)
#define EMEX64_MC_ERR_NONE          (0ULL << EMEX64_MC_ERR_SHIFT)
#define EMEX64_MC_ERR_SEQUENCE      (1ULL << EMEX64_MC_ERR_SHIFT)
#define EMEX64_MC_ERR_BAD_TIMING    (2ULL << EMEX64_MC_ERR_SHIFT)
#define EMEX64_MC_ERR_BAD_PATTERN   (3ULL << EMEX64_MC_ERR_SHIFT)

typedef struct __E64Core *E64CoreRef;

UInt64 emex64_mc_read(E64CoreRef core, void *device, UInt64 offset, EFSize size);
void emex64_mc_write(E64CoreRef core, void *device, UInt64 offset, UInt64 value, EFSize size);

#endif /* EMEX64VM_DEVICE_MC_H */
