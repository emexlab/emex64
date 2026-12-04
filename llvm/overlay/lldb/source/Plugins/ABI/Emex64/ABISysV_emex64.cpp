//===-- ABISysV_emex64.cpp ------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "ABISysV_emex64.h"

#include "lldb/Core/Module.h"
#include "lldb/Core/PluginManager.h"
#include "lldb/Core/Value.h"
#include "lldb/Symbol/UnwindPlan.h"
#include "lldb/Target/Process.h"
#include "lldb/Target/RegisterContext.h"
#include "lldb/Target/StackFrame.h"
#include "lldb/Target/Target.h"
#include "lldb/Target/Thread.h"
#include "lldb/Utility/ConstString.h"
#include "lldb/Utility/DataExtractor.h"
#include "lldb/Utility/LLDBLog.h"
#include "lldb/Utility/Log.h"
#include "lldb/Utility/RegisterValue.h"
#include "lldb/ValueObject/ValueObjectConstResult.h"
#include "lldb/ValueObject/ValueObjectMemory.h"
#include "lldb/ValueObject/ValueObjectRegister.h"

#include "Utility/Emex64_DWARF_Registers.h"

#include "llvm/IR/DerivedTypes.h"
#include "llvm/TargetParser/Triple.h"

using namespace lldb;
using namespace lldb_private;

LLDB_PLUGIN_DEFINE_ADV(ABISysV_emex64, ABIEmex64)

#define DEFINE_REG(reg, encoding, format, generic_kind)                             \
    {                                                                               \
        #reg, nullptr, 8, 0, encoding, format,                                      \
        {emex64_dwarf::dwarf_##reg, emex64_dwarf::dwarf_##reg, generic_kind,        \
        LLDB_INVALID_REGNUM, LLDB_INVALID_REGNUM},                                  \
        nullptr, nullptr, nullptr,                                                  \
    }

static const RegisterInfo g_register_infos[] = {
    DEFINE_REG(r0, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_ARG1),
    DEFINE_REG(r1, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_ARG2),
    DEFINE_REG(r2, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_ARG3),
    DEFINE_REG(r3, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_ARG4),
    DEFINE_REG(r4, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_ARG5),
    DEFINE_REG(r5, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_ARG6),
    DEFINE_REG(r6, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(r7, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(r8, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(r9, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(rr, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er0, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er1, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er2, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er3, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er4, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er5, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er6, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er7, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er8, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er9, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er10, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er11, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er12, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er13, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er14, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(er15, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
    DEFINE_REG(sp, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_SP),
    DEFINE_REG(fp, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_FP),
    DEFINE_REG(cf, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_FLAGS),
    DEFINE_REG(pc, eEncodingUint, eFormatHex, LLDB_REGNUM_GENERIC_PC),
    DEFINE_REG(fr0, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr1, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr2, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr3, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr4, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr5, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr6, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr7, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr8, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr9, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr10, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr11, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr12, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr13, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr14, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fr15, eEncodingIEEE754, eFormatFloat, LLDB_INVALID_REGNUM),
    DEFINE_REG(fpc, eEncodingUint, eFormatHex, LLDB_INVALID_REGNUM),
};

#undef DEFINE_REG

static const uint32_t k_num_register_infos = sizeof(g_register_infos) / sizeof(RegisterInfo);
static const size_t g_regs_for_args_count = 6U;

const lldb_private::RegisterInfo *ABISysV_emex64::GetRegisterInfoArray(uint32_t &count)
{
    count = k_num_register_infos;
    return g_register_infos;
}

//------------------------------------------------------------------
// Static Functions
//------------------------------------------------------------------

ABISP ABISysV_emex64::CreateInstance(lldb::ProcessSP process_sp,
                                     const ArchSpec &arch)
{
    if(arch.GetTriple().getArch() == llvm::Triple::emex64)
    {
        return ABISP(new ABISysV_emex64(std::move(process_sp), MakeMCRegisterInfo(arch)));
    }
    return ABISP();
}

static bool UpdateRegister(RegisterContext *reg_ctx,
                           const lldb::RegisterKind reg_kind,
                           const uint32_t reg_num,
                           const addr_t value)
{
    Log *log = GetLog(LLDBLog::Expressions);

    const RegisterInfo *reg_info = reg_ctx->GetRegisterInfo(reg_kind, reg_num);
    if(!reg_info)
    {
        LLDB_LOG(log, "No register {0} of kind {1}", reg_num, (int)reg_kind);
        return false;
    }

    LLDB_LOG(log, "Writing {0}: 0x{1:x}", reg_info->name, static_cast<uint64_t>(value));
    if(!reg_ctx->WriteRegisterFromUnsigned(reg_info, value))
    {
        LLDB_LOG(log, "Writing {0}: failed", reg_info->name);
        return false;
    }
    return true;
}

bool ABISysV_emex64::PrepareTrivialCall(Thread &thread,
                                        addr_t sp,
                                        addr_t func_addr,
                                        addr_t return_addr,
                                        llvm::ArrayRef<addr_t> args) const
{
    Log *log = GetLog(LLDBLog::Expressions);

    const auto reg_ctx_sp = thread.GetRegisterContext();
    if(!reg_ctx_sp)
    {
        LLDB_LOG(log, "Failed to get RegisterContext");
        return false;
    }

    if(args.size() > g_regs_for_args_count)
    {
        LLDB_LOG(log, "Function has {0} arguments, but only {1} are allowed!", args.size(), g_regs_for_args_count);
        return false;
    }

    ProcessSP process_sp = thread.GetProcess();
    if(!process_sp)
    {
        return false;
    }

    for(size_t idx = 0; idx < args.size(); ++idx)
    {
        if(!UpdateRegister(reg_ctx_sp.get(), eRegisterKindGeneric, LLDB_REGNUM_GENERIC_ARG1 + idx, args[idx]))
        {
            return false;
        }
    }

    const RegisterInfo *fp_reg_info = reg_ctx_sp->GetRegisterInfo(eRegisterKindGeneric, LLDB_REGNUM_GENERIC_FP);
    if(!fp_reg_info)
    {
        return false;
    }
    const addr_t caller_fp = reg_ctx_sp->ReadRegisterAsUnsigned(fp_reg_info, 0);

    sp &= ~(0xfull);

    Status error;
    if(!process_sp->WritePointerToMemory(sp, return_addr, error))
    {
        LLDB_LOG(log, "Failed to write the return address: {0}", error);
        return false;
    }
    sp -= 8;
    if(!process_sp->WritePointerToMemory(sp, caller_fp, error))
    {
        LLDB_LOG(log, "Failed to write the frame pointer: {0}", error);
        return false;
    }
    sp -= 8;

    if(!UpdateRegister(reg_ctx_sp.get(), eRegisterKindGeneric, LLDB_REGNUM_GENERIC_FP, sp))
    {
        return false;
    }
    if(!UpdateRegister(reg_ctx_sp.get(), eRegisterKindGeneric, LLDB_REGNUM_GENERIC_SP, sp))
    {
        return false;
    }
    if(!UpdateRegister(reg_ctx_sp.get(), eRegisterKindGeneric, LLDB_REGNUM_GENERIC_PC, func_addr))
    {
        return false;
    }

    LLDB_LOG(log, "ABISysV_emex64::{0}() success", __FUNCTION__);
    return true;
}

bool ABISysV_emex64::GetArgumentValues(Thread &thread,
                                       ValueList &values) const
{
    return false;
}

Status ABISysV_emex64::SetReturnValueObject(StackFrameSP &frame_sp,
                                            ValueObjectSP &new_value_sp)
{
    if(!new_value_sp)
    {
        return Status::FromErrorString("Empty value object for return value.");
    }

    CompilerType compiler_type = new_value_sp->GetCompilerType();
    if(!compiler_type)
    {
        return Status::FromErrorString("Null clang type for return value.");
    }

    Thread *thread = frame_sp->GetThread().get();
    RegisterContext *reg_ctx = thread->GetRegisterContext().get();
    if(!reg_ctx)
    {
        return Status::FromErrorString("No registers to put a return value in.");
    }

    DataExtractor data;
    Status error;
    const size_t num_bytes = new_value_sp->GetData(data, error);
    if(error.Fail())
    {
        return error;
    }

    /* only what fits in one register */
    const uint32_t type_flags = compiler_type.GetTypeInfo();
    if(num_bytes > 8 || !(type_flags & (eTypeIsInteger | eTypeIsPointer)))
    {
        return Status::FromErrorString("Only integers and pointers of up to 8 bytes can be set as a return value on emex64.");
    }

    const RegisterInfo *reg_info = reg_ctx->GetRegisterInfoByName("rr");
    if(!reg_info)
    {
        return Status::FromErrorString("There is no register rr.");
    }

    lldb::offset_t offset = 0;
    const uint64_t raw_value = data.GetMaxU64(&offset, num_bytes);
    if(!reg_ctx->WriteRegisterFromUnsigned(reg_info, raw_value))
    {
        return Status::FromErrorString("Couldn't write rr.");
    }

    return Status();
}

template <typename T> static void SetInteger(Scalar &scalar,
                                             uint64_t raw_value,
                                             bool is_signed)
{
    static_assert(std::is_unsigned<T>::value, "T must be an unsigned type.");
    raw_value &= std::numeric_limits<T>::max();
    if(is_signed)
    {
        scalar = static_cast<typename std::make_signed<T>::type>(raw_value);
    }
    else
    {
        scalar = static_cast<T>(raw_value);
    }
}

static bool SetSizedInteger(Scalar &scalar,
                            uint64_t raw_value,
                            uint8_t size_in_bytes,
                            bool is_signed)
{
    switch(size_in_bytes)
    {
        default:
            return false;
        case sizeof(uint64_t):
            SetInteger<uint64_t>(scalar, raw_value, is_signed);
            break;
        case sizeof(uint32_t):
            SetInteger<uint32_t>(scalar, raw_value, is_signed);
            break;
        case sizeof(uint16_t):
            SetInteger<uint16_t>(scalar, raw_value, is_signed);
            break;
        case sizeof(uint8_t):
            SetInteger<uint8_t>(scalar, raw_value, is_signed);
            break;
    }

    return true;
}

static bool SetSizedFloat(Scalar &scalar,
                          uint64_t raw_value,
                          uint8_t size_in_bytes)
{
    switch(size_in_bytes)
    {
        default:
            return false;
        case sizeof(uint64_t):
        {
            double value;
            memcpy(&value, &raw_value, sizeof(value));
            scalar = value;
            break;
        }
        case sizeof(uint32_t):
        {
            const uint32_t raw_float = static_cast<uint32_t>(raw_value);
            float value;
            memcpy(&value, &raw_float, sizeof(value));
            scalar = value;
            break;
        }
    }

    return true;
}
ValueObjectSP ABISysV_emex64::GetReturnValueObjectSimple(Thread &thread,
                                                         CompilerType &compiler_type) const
{
    ValueObjectSP return_valobj_sp;

    if(!compiler_type)
    {
        return return_valobj_sp;
    }

    auto reg_ctx = thread.GetRegisterContext();
    if(!reg_ctx)
    {
        return return_valobj_sp;
    }

    Value value;
    value.SetCompilerType(compiler_type);

    const uint32_t type_flags = compiler_type.GetTypeInfo();
    const size_t byte_size = llvm::expectedToOptional(compiler_type.GetByteSize(&thread)).value_or(0);

    if(type_flags & (eTypeIsInteger | eTypeIsPointer))
    {
        const RegisterInfo *reg_info = reg_ctx->GetRegisterInfoByName("rr");
        if(!reg_info)
        {
            return return_valobj_sp;
        }
        const uint64_t raw_value = reg_ctx->ReadRegisterAsUnsigned(reg_info, 0);

        if(type_flags & eTypeIsPointer)
        {
            value.GetScalar() = raw_value;
        }
        else if(!SetSizedInteger(value.GetScalar(), raw_value, byte_size, type_flags & eTypeIsSigned))
        {
            return return_valobj_sp;
        }
    }
    else if (compiler_type.IsRealFloatingPointType())
    {
        const RegisterInfo *reg_info = reg_ctx->GetRegisterInfoByName("fr0");
        if(!reg_info)
        {
            return return_valobj_sp;
        }
        const uint64_t raw_value = reg_ctx->ReadRegisterAsUnsigned(reg_info, 0);
        if(!SetSizedFloat(value.GetScalar(), raw_value, byte_size))
        {
            return return_valobj_sp;
        }
    }
    else
    {
        return return_valobj_sp;
    }

    value.SetValueType(Value::ValueType::Scalar);
    return ValueObjectConstResult::Create(thread.GetStackFrameAtIndex(0).get(), value, ConstString(""));
}

ValueObjectSP ABISysV_emex64::GetReturnValueObjectImpl(Thread &thread,
                                                       CompilerType &return_compiler_type) const
{
    return GetReturnValueObjectSimple(thread, return_compiler_type);
}

static UnwindPlanSP CreateFramePlan(const char *name)
{
    const uint32_t pc_reg_num = emex64_dwarf::dwarf_pc;
    const uint32_t sp_reg_num = emex64_dwarf::dwarf_sp;
    const uint32_t fp_reg_num = emex64_dwarf::dwarf_fp;

    UnwindPlan::Row row;
    row.GetCFAValue().SetIsRegisterPlusOffset(fp_reg_num, 16);
    row.SetRegisterLocationToAtCFAPlusOffset(pc_reg_num, 0, true);
    row.SetRegisterLocationToAtCFAPlusOffset(fp_reg_num, -8, true);
    row.SetRegisterLocationToIsCFAPlusOffset(sp_reg_num, 0, true);

    auto plan_sp = std::make_shared<UnwindPlan>(eRegisterKindDWARF);
    plan_sp->AppendRow(std::move(row));
    plan_sp->SetSourceName(name);
    plan_sp->SetSourcedFromCompiler(eLazyBoolNo);
    plan_sp->SetUnwindPlanValidAtAllInstructions(eLazyBoolYes);
    return plan_sp;
}

UnwindPlanSP ABISysV_emex64::CreateFunctionEntryUnwindPlan()
{
    return CreateFramePlan("emex64 at-func-entry default");
}

UnwindPlanSP ABISysV_emex64::CreateDefaultUnwindPlan()
{
    return CreateFramePlan("emex64 default unwind plan");
}

bool ABISysV_emex64::RegisterIsVolatile(const RegisterInfo *reg_info)
{
    return !RegisterIsCalleeSaved(reg_info);
}

bool ABISysV_emex64::RegisterIsCalleeSaved(const RegisterInfo *reg_info)
{
    if(!reg_info)
    {
        return false;
    }

    llvm::StringRef name(reg_info->name);
    if(name == "sp" || name == "fp" || name == "pc")
    {
        return true;
    }

    unsigned number = 0;
    if(name.consume_front("er") && !name.getAsInteger(10, number))
    {
        return number >= 8 && number <= 15;
    }
    if(name.consume_front("fr") && !name.getAsInteger(10, number))
    {
        return number >= 8 && number <= 15;
    }
    if(name.consume_front("r") && !name.getAsInteger(10, number))
    {
        return number >= 6 && number <= 9;
    }

    return false;
}

void ABISysV_emex64::Initialize()
{
    PluginManager::RegisterPlugin(GetPluginNameStatic(), "System V ABI for emex64 targets", CreateInstance);
}

void ABISysV_emex64::Terminate()
{
    PluginManager::UnregisterPlugin(CreateInstance);
}
