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
#include <EmexToolchain/ETVirtualMachine/E64Machine.h>
#include <EmexToolchain/ETVirtualMachine/E64Memory.h>
#include <EmexToolchain/ETVirtualMachine/device/internal/controller/mem.h>

static void emex64_mc_write_dram_ctrl(E64MemoryRef memoryRef,
                                      UInt64 val)
{
    E64Memory memory = (E64Memory)memoryRef;
    if(memory == NULL || memory->dram_locked)
    {
        return;
    }

    memory->dram_ctrl = val;
    memory->dram_status &= ~EMEX64_MC_ERR_MASK;

    if(!(val & EMEX64_MC_CTRL_PWR_EN))
    {
        memory->dram_status = 0;
        memory->dram_eye = 0;
        E64MemorySetDRAMEnabled(memoryRef, false);
        return;
    }
    memory->dram_status |= EMEX64_MC_STAT_PWR_OK;

    if(!(val & EMEX64_MC_CTRL_PLL_EN))
    {
        memory->dram_status &= ~(EMEX64_MC_STAT_PLL_LOCKED | EMEX64_MC_STAT_ZQ_DONE | EMEX64_MC_STAT_TRAIN_DONE | EMEX64_MC_STAT_READY);
        memory->dram_eye = 0;
        E64MemorySetDRAMEnabled(memoryRef, false);
        return;
    }
    memory->dram_status |= EMEX64_MC_STAT_PLL_LOCKED;

    if(val & EMEX64_MC_CTRL_ZQ_CAL)
    {
        memory->dram_status |= EMEX64_MC_STAT_ZQ_DONE;
    }

    if(val & EMEX64_MC_CTRL_EYE_TRAIN)
    {
        if(!(memory->dram_status & EMEX64_MC_STAT_ZQ_DONE))
        {
            memory->dram_status |= EMEX64_MC_ERR_SEQUENCE;
            return;
        }

        UInt8 tcl = (UInt8)(memory->dram_timing & 0xFF);
        UInt8 trcd = (UInt8)((memory->dram_timing >> 8) & 0xFF);
        UInt8 trp = (UInt8)((memory->dram_timing >> 16) & 0xFF);
        UInt8 tras = (UInt8)((memory->dram_timing >> 24) & 0xFF);
        if(tcl < 4 || trcd < 4 || trp < 4 || tras < (tcl + trcd))
        {
            memory->dram_status |= EMEX64_MC_ERR_BAD_TIMING;
            return;
        }

        if(memory->dram_pattern == 0 || memory->dram_pattern == ~0ULL)
        {
            memory->dram_status |= EMEX64_MC_ERR_BAD_PATTERN;
            return;
        }

        UInt32 taps = (0x1EU << 24) | (0x20U << 16) | (0x1FU << 8) | 0x21U;
        UInt32 sig = (UInt32)((memory->dram_pattern ^ (memory->dram_pattern >> 32)) * 0x9E3779B1U);
        memory->dram_eye = ((UInt64)taps << 32) | sig;
        memory->dram_status |= EMEX64_MC_STAT_TRAIN_DONE;
    }

    if(val & EMEX64_MC_CTRL_DRAM_EN)
    {
        if(!(memory->dram_status & EMEX64_MC_STAT_TRAIN_DONE))
        {
            memory->dram_status |= EMEX64_MC_ERR_SEQUENCE;
            return;
        }
        memory->dram_status |= EMEX64_MC_STAT_READY;
        E64MemorySetDRAMEnabled(memoryRef, true);
    }
    else
    {
        memory->dram_status &= ~EMEX64_MC_STAT_READY;
        E64MemorySetDRAMEnabled(memoryRef, false);
    }
}

UInt64 emex64_mc_read(E64CoreRef core,
                      void *device,
                      UInt64 offset,
                      EFSize size)
{
    E64Memory memory = (E64Memory)core->machine->memory;
    if(memory == NULL)
    {
        return 0;
    }

    switch(offset)
    {
        case EMEX64_MC_REG_SIZE:
            return E64MemoryGetDRAMSize(core->machine->memory);
        case EMEX64_MC_REG_KTRR_SIZE:
            return E64MemoryGetKTRRSize(core->machine->memory);
        case EMEX64_MC_REG_KTRR_LOCKED:
            return E64MemoryIsKTRRLocked(core->machine->memory);
        case EMEX64_MC_REG_KTRR_BASE:
            return E64MemoryGetKTRRBase(core->machine->memory);
        case EMEX64_MC_REG_DRAM_BASE:
            return EMEX64_DRAM_BASE;
        case EMEX64_MC_REG_DRAM_CTRL:
            return memory->dram_ctrl;
        case EMEX64_MC_REG_DRAM_STATUS:
            return memory->dram_status;
        case EMEX64_MC_REG_DRAM_TIMING:
            return memory->dram_timing;
        case EMEX64_MC_REG_DRAM_PATTERN:
            return memory->dram_pattern;
        case EMEX64_MC_REG_DRAM_EYE:
            return memory->dram_eye;
        case EMEX64_MC_REG_DRAM_LOCK:
            return memory->dram_locked ? 1ULL : 0ULL;
        default:
            return 0;
    }
}

void emex64_mc_write(E64CoreRef core,
                     void *device,
                     UInt64 offset,
                     UInt64 value,
                     EFSize size)
{
    E64Memory memory = (E64Memory)core->machine->memory;
    if(memory == NULL)
    {
        return;
    }

    switch(offset)
    {
        case EMEX64_MC_REG_KTRR_SIZE:
            if(!E64MemorySetKTRRSize(core->machine->memory, value))
            {
                core->cr_state.crexc.exception = kE64ExceptionKTRRViolation;
            }
            return;
        case EMEX64_MC_REG_KTRR_BASE:
            if(!E64MemorySetKTRRBase(core->machine->memory, value))
            {
                core->cr_state.crexc.exception = kE64ExceptionKTRRViolation;
            }
            return;
        case EMEX64_MC_REG_KTRR_LOCKED:
            if(E64MemoryIsKTRRLocked(core->machine->memory))
            {
                core->cr_state.crexc.exception = kE64ExceptionKTRRViolation;
                return;
            }
            E64MemoryLockKTRR(core->machine->memory);
            return;
        case EMEX64_MC_REG_DRAM_CTRL:
            emex64_mc_write_dram_ctrl(core->machine->memory, value);
            return;
        case EMEX64_MC_REG_DRAM_TIMING:
            if(!memory->dram_locked)
            {
                memory->dram_timing = value;
                memory->dram_status &= ~(EMEX64_MC_STAT_TRAIN_DONE | EMEX64_MC_STAT_READY);
                E64MemorySetDRAMEnabled(core->machine->memory, false);
            }
            return;
        case EMEX64_MC_REG_DRAM_PATTERN:
            if(!memory->dram_locked)
            {
                memory->dram_pattern = value;
                memory->dram_status &= ~(EMEX64_MC_STAT_TRAIN_DONE | EMEX64_MC_STAT_READY);
                E64MemorySetDRAMEnabled(core->machine->memory, false);
            }
            return;
        case EMEX64_MC_REG_DRAM_LOCK:
            if(value & 1ULL)
            {
                memory->dram_locked = true;
            }
            return;
        default:
            return;
    }
}
