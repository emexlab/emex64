//===-- RegisterInfoPOSIX_emex64.cpp --------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include <cassert>
#include <lldb/Utility/Flags.h>
#include <stddef.h>

#include "lldb/lldb-defines.h"
#include "llvm/Support/Compiler.h"

#include "RegisterInfoPOSIX_emex64.h"

#define GPR_OFFSET(idx) ((idx)*8 + 0)
#define FPR_OFFSET(idx) ((idx)*8 + sizeof(RegisterInfoPOSIX_emex64::GPR))

#define DECLARE_REGISTER_INFOS_EMEX64_STRUCT
#include "RegisterInfos_emex64.h"
#undef DECLARE_REGISTER_INFOS_EMEX64_STRUCT

const lldb_private::RegisterInfo *RegisterInfoPOSIX_emex64::GetRegisterInfoPtr(const lldb_private::ArchSpec &target_arch)
{
    switch(target_arch.GetMachine())
    {
        case llvm::Triple::emex64:
            return g_register_infos_emex64;
        default:
            assert(false && "Unhandled target architecture.");
            return nullptr;
    }
}

uint32_t RegisterInfoPOSIX_emex64::GetRegisterInfoCount(const lldb_private::ArchSpec &target_arch)
{
    switch(target_arch.GetMachine())
    {
        case llvm::Triple::emex64:
            return static_cast<uint32_t>(sizeof(g_register_infos_emex64) / sizeof(g_register_infos_emex64[0]));
        default:
            assert(false && "Unhandled target architecture.");
            return 0;
    }
}

enum {
  k_num_gpr_registers = gpr_last_emex64 - gpr_first_emex64 + 1,
  k_num_fpr_registers = fpr_last_emex64 - fpr_first_emex64 + 1,
  k_num_register_sets = 2
};

static const uint32_t g_gpr_regnums_emex64[] = {
    gpr_r0_emex64, gpr_r1_emex64, gpr_r2_emex64, gpr_r3_emex64, gpr_r4_emex64,
    gpr_r5_emex64, gpr_r6_emex64, gpr_r7_emex64, gpr_r8_emex64, gpr_r9_emex64,
    gpr_rr_emex64, gpr_er0_emex64, gpr_er1_emex64, gpr_er2_emex64,
    gpr_er3_emex64, gpr_er4_emex64, gpr_er5_emex64, gpr_er6_emex64,
    gpr_er7_emex64, gpr_er8_emex64, gpr_er9_emex64, gpr_er10_emex64,
    gpr_er11_emex64, gpr_er12_emex64, gpr_er13_emex64, gpr_er14_emex64,
    gpr_er15_emex64, gpr_sp_emex64, gpr_fp_emex64, gpr_cf_emex64,
    gpr_pc_emex64,
    LLDB_INVALID_REGNUM
};

static_assert(((sizeof g_gpr_regnums_emex64 / sizeof g_gpr_regnums_emex64[0]) - 1) == k_num_gpr_registers, "g_gpr_regnums_emex64 has wrong number of register infos");

static const uint32_t g_fpr_regnums_emex64[] = {
    fpr_fr0_emex64, fpr_fr1_emex64, fpr_fr2_emex64, fpr_fr3_emex64,
    fpr_fr4_emex64, fpr_fr5_emex64, fpr_fr6_emex64, fpr_fr7_emex64,
    fpr_fr8_emex64, fpr_fr9_emex64, fpr_fr10_emex64, fpr_fr11_emex64,
    fpr_fr12_emex64, fpr_fr13_emex64, fpr_fr14_emex64, fpr_fr15_emex64,
    fpr_fpc_emex64,
    LLDB_INVALID_REGNUM
};

static_assert(((sizeof g_fpr_regnums_emex64 / sizeof g_fpr_regnums_emex64[0]) - 1) == k_num_fpr_registers, "g_fpr_regnums_emex64 has wrong number of register infos");

static const lldb_private::RegisterSet g_reg_sets_emex64[k_num_register_sets] = {{ "General Purpose Registers", "gpr", k_num_gpr_registers, g_gpr_regnums_emex64}, {"Floating Point Registers", "fpr", k_num_fpr_registers, g_fpr_regnums_emex64 }};

RegisterInfoPOSIX_emex64::RegisterInfoPOSIX_emex64(const lldb_private::ArchSpec &target_arch, lldb_private::Flags flags): lldb_private::RegisterInfoAndSetInterface(target_arch), m_register_info_p(GetRegisterInfoPtr(target_arch)), m_register_info_count(GetRegisterInfoCount(target_arch)) {}

uint32_t RegisterInfoPOSIX_emex64::GetRegisterCount() const
{
    return m_register_info_count;
}

size_t RegisterInfoPOSIX_emex64::GetGPRSize() const
{
    return sizeof(struct RegisterInfoPOSIX_emex64::GPR);
}

size_t RegisterInfoPOSIX_emex64::GetFPRSize() const
{
    return sizeof(struct RegisterInfoPOSIX_emex64::FPR);
}

const lldb_private::RegisterInfo *RegisterInfoPOSIX_emex64::GetRegisterInfo() const
{
    return m_register_info_p;
}

size_t RegisterInfoPOSIX_emex64::GetRegisterSetCount() const
{
    return k_num_register_sets;
}

size_t RegisterInfoPOSIX_emex64::GetRegisterSetFromRegisterIndex(uint32_t reg_index) const
{
    if(reg_index >= gpr_first_emex64 && reg_index <= gpr_last_emex64)
    {
        return GPRegSet;
    }
    if(reg_index >= fpr_first_emex64 && reg_index <= fpr_last_emex64)
    {
        return FPRegSet;
    }
    return LLDB_INVALID_REGNUM;
}

const lldb_private::RegisterSet *RegisterInfoPOSIX_emex64::GetRegisterSet(size_t set_index) const
{
    if(set_index < GetRegisterSetCount())
    {
        return &g_reg_sets_emex64[set_index];
    }
    return nullptr;
}
