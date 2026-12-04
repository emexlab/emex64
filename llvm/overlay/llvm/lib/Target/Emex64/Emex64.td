//===-- Emex64.td ------------------------------------------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

include "llvm/Target/Target.td"

//===----------------------------------------------------------------------===//
// Subtarget features
//===----------------------------------------------------------------------===//

def FeatureFPU : SubtargetFeature<"fpu", "HasFPU", "true", "The floating point unit (ISA v18)">;
def HasFPU : Predicate<"Subtarget->hasFPU()">, AssemblerPredicate<(all_of FeatureFPU), "fpu">;

def FeaturePAuth : SubtargetFeature<"pauth", "HasPAuth", "true", "emex64e pointer authentication: pacia, autia, pacda, autda, xpac, pacret, reta">;
def HasPAuth : Predicate<"Subtarget->hasPAuth()">, AssemblerPredicate<(all_of FeaturePAuth), "pauth">;

def FeatureISA19 : SubtargetFeature<"isa19", "HasISA19", "true", "ISA v19: sext, cblt, clz, ctz, popcnt, mulh, umulh, adc, sbb">;
def HasISA19 : Predicate<"Subtarget->hasISA19()">, AssemblerPredicate<(all_of FeatureISA19), "isa19">;

def FeatureISA20 : SubtargetFeature<"isa20", "HasISA20", "true", "ISA v20: rdtime, wfe/sev/pause, cbeq/cbne/cbge/cbltu/cbgeu, ldsb/ldsw/ldsd, ldadd/ldand/ldor/ldxor/swpadd, tlbi", [FeatureISA19]>;
def HasISA20 : Predicate<"Subtarget->hasISA20()">, AssemblerPredicate<(all_of FeatureISA20), "isa20">;

def FeatureISA21 : SubtargetFeature<"isa21", "HasISA21", "true", "ISA v21: double word arithmetic (addd/iaddd, subd/isubd, muld/imuld, shld/ishld, shrd, sard, divd, idivd, modd)", [FeatureISA20]>;
def HasISA21 : Predicate<"Subtarget->hasISA21()">, AssemblerPredicate<(all_of FeatureISA21), "isa21">;

def FeatureISA22 : SubtargetFeature<"isa22", "HasISA22", "true", "ISA v22: bl with the arguments of the call (bl target, arg, ...)", [FeatureISA21]>;
def HasISA22 : Predicate<"Subtarget->hasISA22()">, AssemblerPredicate<(all_of FeatureISA22), "isa22">;

def FeatureISA23 : SubtargetFeature<"isa23", "HasISA23", "true", "ISA v23: brk", [FeatureISA22]>;
def HasISA23 : Predicate<"Subtarget->hasISA23()">, AssemblerPredicate<(all_of FeatureISA23), "isa23">;

def FeatureISA25 : SubtargetFeature<"isa25", "HasISA25", "true","ISA v25: cryptographic instructions",[FeatureISA23]>;
def HasISA25 : Predicate<"Subtarget->hasISA25()">, AssemblerPredicate<(all_of FeatureISA25), "isa25">;

include "Emex64RegisterInfo.td"
include "Emex64CallingConv.td"
include "Emex64InstrInfo.td"

def Emex64InstrInfo : InstrInfo;

defm : RemapAllTargetPseudoPointerOperands<GPR>;

def Emex64AsmParser : AsmParser
{
    let ShouldEmitMatchRegisterName = 1;
}

def Emex64AsmWriter : AsmWriter
{
    int PassSubtarget = 1;
}

//===----------------------------------------------------------------------===//
// Processors
//===----------------------------------------------------------------------===//

def : ProcessorModel<"generic", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeatureISA21, FeatureISA22, FeatureISA23, FeatureISA25, FeaturePAuth]>;
def : ProcessorModel<"emex64-v17", NoSchedModel, []>;
def : ProcessorModel<"emex64-v18", NoSchedModel, [FeatureFPU]>;
def : ProcessorModel<"emex64-v19", NoSchedModel, [FeatureFPU, FeatureISA19]>;
def : ProcessorModel<"emex64-v20", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20]>;
def : ProcessorModel<"emex64e", NoSchedModel, [FeatureFPU, FeatureISA19, FeaturePAuth]>;
def : ProcessorModel<"emex64e-v20", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeaturePAuth]>;
def : ProcessorModel<"emex64-v21", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeatureISA21]>;
def : ProcessorModel<"emex64e-v21", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeatureISA21, FeaturePAuth]>;
def : ProcessorModel<"emex64-v22", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeatureISA21, FeatureISA22]>;
def : ProcessorModel<"emex64e-v22", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeatureISA21, FeatureISA22, FeaturePAuth]>;
def : ProcessorModel<"emex64-v23", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeatureISA21, FeatureISA22, FeatureISA23]>;
def : ProcessorModel<"emex64e-v23", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeatureISA21, FeatureISA22, FeatureISA23, FeaturePAuth]>;
def : ProcessorModel<"emex64-v25", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeatureISA21, FeatureISA22, FeatureISA23, FeatureISA25]>;
def : ProcessorModel<"emex64e-v25", NoSchedModel, [FeatureFPU, FeatureISA19, FeatureISA20, FeatureISA21, FeatureISA22, FeatureISA23, FeatureISA25, FeaturePAuth]>;

def Emex64 : Target {
    let InstructionSet = Emex64InstrInfo;
    let AssemblyParsers = [Emex64AsmParser];
    let AssemblyWriters = [Emex64AsmWriter];
    let AllowRegisterRenaming = 1;
}
