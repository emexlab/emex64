//===-- lldb-emex64-register-enums.h -------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLDB_SOURCE_PLUGINS_PROCESS_UTILITY_LLDB_EMEX64_REGISTER_ENUMS_H
#define LLDB_SOURCE_PLUGINS_PROCESS_UTILITY_LLDB_EMEX64_REGISTER_ENUMS_H

enum {
    gpr_first_emex64 = 0,
    gpr_r0_emex64 = gpr_first_emex64,
    gpr_r1_emex64,
    gpr_r2_emex64,
    gpr_r3_emex64,
    gpr_r4_emex64,
    gpr_r5_emex64,
    gpr_r6_emex64,
    gpr_r7_emex64,
    gpr_r8_emex64,
    gpr_r9_emex64,
    gpr_rr_emex64,
    gpr_er0_emex64,
    gpr_er1_emex64,
    gpr_er2_emex64,
    gpr_er3_emex64,
    gpr_er4_emex64,
    gpr_er5_emex64,
    gpr_er6_emex64,
    gpr_er7_emex64,
    gpr_er8_emex64,
    gpr_er9_emex64,
    gpr_er10_emex64,
    gpr_er11_emex64,
    gpr_er12_emex64,
    gpr_er13_emex64,
    gpr_er14_emex64,
    gpr_er15_emex64,
    gpr_sp_emex64,
    gpr_fp_emex64,
    gpr_cf_emex64,
    gpr_pc_emex64,
    gpr_last_emex64 = gpr_pc_emex64,

    fpr_first_emex64,
    fpr_fr0_emex64 = fpr_first_emex64,
    fpr_fr1_emex64,
    fpr_fr2_emex64,
    fpr_fr3_emex64,
    fpr_fr4_emex64,
    fpr_fr5_emex64,
    fpr_fr6_emex64,
    fpr_fr7_emex64,
    fpr_fr8_emex64,
    fpr_fr9_emex64,
    fpr_fr10_emex64,
    fpr_fr11_emex64,
    fpr_fr12_emex64,
    fpr_fr13_emex64,
    fpr_fr14_emex64,
    fpr_fr15_emex64,
    fpr_fpc_emex64,
    fpr_last_emex64 = fpr_fpc_emex64,

    k_num_registers_emex64
};

#endif /* LLDB_SOURCE_PLUGINS_PROCESS_UTILITY_LLDB_EMEX64_REGISTER_ENUMS_H */
