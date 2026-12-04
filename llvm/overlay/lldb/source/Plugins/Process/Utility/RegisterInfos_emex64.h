//===-- RegisterInfos_emex64.h ----------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifdef DECLARE_REGISTER_INFOS_EMEX64_STRUCT

#include <stddef.h>

#include "lldb/lldb-defines.h"
#include "lldb/lldb-enumerations.h"
#include "lldb/lldb-private.h"

#include "Utility/Emex64_DWARF_Registers.h"
#include "lldb-emex64-register-enums.h"

#ifndef GPR_OFFSET
#error GPR_OFFSET must be defined before including this header file
#endif

#ifndef FPR_OFFSET
#error FPR_OFFSET must be defined before including this header file
#endif

#define EMEX64_KIND(set, reg, generic_kind)                                         \
    {                                                                               \
        emex64_dwarf::dwarf_##reg, emex64_dwarf::dwarf_##reg, generic_kind,         \
        LLDB_INVALID_REGNUM, set##_##reg##_emex64                                   \
    }

#define DEFINE_GPR64(reg, generic_kind)                                             \
    {                                                                               \
        #reg, nullptr, 8, GPR_OFFSET(gpr_##reg##_emex64 - gpr_first_emex64),        \
        lldb::eEncodingUint, lldb::eFormatHex,                                      \
        EMEX64_KIND(gpr, reg, generic_kind), nullptr, nullptr, nullptr,             \
    }

#define DEFINE_FPR64(reg)                                                           \
    {                                                                               \
        #reg, nullptr, 8, FPR_OFFSET(fpr_##reg##_emex64 - fpr_first_emex64),        \
        lldb::eEncodingIEEE754, lldb::eFormatFloat,                                 \
        EMEX64_KIND(fpr, reg, LLDB_INVALID_REGNUM), nullptr, nullptr, nullptr,      \
    }

#define DEFINE_FPC(reg)                                                             \
    {                                                                               \
        #reg, nullptr, 8, FPR_OFFSET(fpr_##reg##_emex64 - fpr_first_emex64),        \
        lldb::eEncodingUint, lldb::eFormatHex,                                      \
        EMEX64_KIND(fpr, reg, LLDB_INVALID_REGNUM), nullptr, nullptr, nullptr,      \
    }

static lldb_private::RegisterInfo g_register_infos_emex64[] = {
    DEFINE_GPR64(r0, LLDB_REGNUM_GENERIC_ARG1),
    DEFINE_GPR64(r1, LLDB_REGNUM_GENERIC_ARG2),
    DEFINE_GPR64(r2, LLDB_REGNUM_GENERIC_ARG3),
    DEFINE_GPR64(r3, LLDB_REGNUM_GENERIC_ARG4),
    DEFINE_GPR64(r4, LLDB_REGNUM_GENERIC_ARG5),
    DEFINE_GPR64(r5, LLDB_REGNUM_GENERIC_ARG6),
    DEFINE_GPR64(r6, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(r7, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(r8, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(r9, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(rr, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er0, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er1, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er2, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er3, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er4, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er5, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er6, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er7, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er8, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er9, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er10, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er11, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er12, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er13, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er14, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(er15, LLDB_INVALID_REGNUM),
    DEFINE_GPR64(sp, LLDB_REGNUM_GENERIC_SP),
    DEFINE_GPR64(fp, LLDB_REGNUM_GENERIC_FP),
    DEFINE_GPR64(cf, LLDB_REGNUM_GENERIC_FLAGS),
    DEFINE_GPR64(pc, LLDB_REGNUM_GENERIC_PC),

    DEFINE_FPR64(fr0),
    DEFINE_FPR64(fr1),
    DEFINE_FPR64(fr2),
    DEFINE_FPR64(fr3),
    DEFINE_FPR64(fr4),
    DEFINE_FPR64(fr5),
    DEFINE_FPR64(fr6),
    DEFINE_FPR64(fr7),
    DEFINE_FPR64(fr8),
    DEFINE_FPR64(fr9),
    DEFINE_FPR64(fr10),
    DEFINE_FPR64(fr11),
    DEFINE_FPR64(fr12),
    DEFINE_FPR64(fr13),
    DEFINE_FPR64(fr14),
    DEFINE_FPR64(fr15),
    DEFINE_FPC(fpc),
};

static_assert((sizeof(g_register_infos_emex64) / sizeof(g_register_infos_emex64[0])) == k_num_registers_emex64, "g_register_infos_emex64 has wrong number of register infos");

#undef EMEX64_KIND
#undef DEFINE_GPR64
#undef DEFINE_FPR64
#undef DEFINE_FPC

#endif /* DECLARE_REGISTER_INFOS_EMEX64_STRUCT */
