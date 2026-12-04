//===-- Emex64ShortForms.cpp ----------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "Emex64.h"
#include "Emex64Subtarget.h"
#include "MCTargetDesc/Emex64MCTargetDesc.h"
#include "llvm/CodeGen/MachineBasicBlock.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineOperand.h"
#include "llvm/IR/Function.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Target/TargetMachine.h"

using namespace llvm;

#define DEBUG_TYPE "emex64-short-forms"

static cl::opt<bool> ListForms("emex64-list-forms", cl::desc("emex64: write inc, dec, neg, not and clr with their lists of registers"), cl::init(true), cl::Hidden);

namespace {

class Emex64ShortForms : public MachineFunctionPass
{
public:
    static char ID;

    Emex64ShortForms() : MachineFunctionPass(ID) {}

    StringRef getPassName() const override
    {
        return "emex64 short forms";
    }

    bool runOnMachineFunction(MachineFunction &MF) override;
};

} /* namespace */

char Emex64ShortForms::ID = 0;

static const unsigned MaxListRegisters = 8;

static bool isSameRegister(const MachineOperand &A,
                           const MachineOperand &B)
{
    return A.isReg() && B.isReg() && A.getReg().isPhysical() && A.getReg() == B.getReg();
}

static unsigned listFormOf(const MachineInstr &MI,
                           Register &Reg)
{
    switch(MI.getOpcode())
    {
        case Emex64::ADDri:
        case Emex64::SUBri:
        {
            const MachineOperand &B = MI.getOperand(2);
            if(!isSameRegister(MI.getOperand(0), MI.getOperand(1)) || !B.isImm() || (B.getImm() != 1 && B.getImm() != -1))
            {
                return 0;
            }
            Reg = MI.getOperand(0).getReg();
            bool Up = (MI.getOpcode() == Emex64::ADDri) == (B.getImm() == 1);
            return Up ? Emex64::INCv : Emex64::DECv;
        }
        case Emex64::SUBir:
            if(!MI.getOperand(1).isImm() || MI.getOperand(1).getImm() != 0 || !isSameRegister(MI.getOperand(0), MI.getOperand(2)))
            {
                return 0;
            }
            Reg = MI.getOperand(0).getReg();
            return Emex64::NEGv;
        case Emex64::NOT:
            if(!isSameRegister(MI.getOperand(0), MI.getOperand(1)))
            {
                return 0;
            }
            Reg = MI.getOperand(0).getReg();
            return Emex64::NOTv;
        case Emex64::MOVri:
        case Emex64::FMOVfi:
            if(!MI.getOperand(0).isReg() || !MI.getOperand(0).getReg().isPhysical() || !MI.getOperand(1).isImm() || MI.getOperand(1).getImm() != 0)
            {
                return 0;
            }
            Reg = MI.getOperand(0).getReg();
            return Emex64::CLRv;
        default:
            return 0;
    }
}

static void addRegister(MachineInstr &List,
                        MachineFunction &MF,
                        Register Reg)
{
    bool Reads = List.getOpcode() != Emex64::CLRv;
    List.addOperand(MF, MachineOperand::CreateReg(Reg, /*isDef=*/false, /*isImp=*/false, /*isKill=*/false, /*isDead=*/false, /*isUndef=*/!Reads));
    List.addOperand(MF, MachineOperand::CreateReg(Reg, /*isDef=*/true, /*isImp=*/true));
}

bool Emex64ShortForms::runOnMachineFunction(MachineFunction &MF)
{
    if(!ListForms)
    {
        return false;
    }

    const TargetInstrInfo &TII = *MF.getSubtarget<Emex64Subtarget>().getInstrInfo();

    bool Join = MF.getTarget().getOptLevel() != CodeGenOptLevel::None && !MF.getFunction().hasOptNone();

    bool Changed = false;
    for(MachineBasicBlock &MBB : MF)
    {
        MachineInstr *Last = nullptr;
        for(MachineBasicBlock::iterator I = MBB.begin(), E = MBB.end(); I != E;)
        {
            MachineInstr &MI = *I++;
            Register Reg;
            unsigned Opc = listFormOf(MI, Reg);
            if(!Opc)
            {
                Last = nullptr;
                continue;
            }

            bool Joins = Join && Last && Last->getOpcode() == Opc && Last->getFlags() == MI.getFlags() && Last->getNumExplicitOperands() < MaxListRegisters;
            if(Opc == Emex64::CLRv && !Joins)
            {
                Register Next;
                if(!Join || I == E || listFormOf(*I, Next) != Emex64::CLRv || I->getFlags() != MI.getFlags())
                {
                    Last = nullptr;
                    continue;
                }
            }

            if(Joins)
            {
                addRegister(*Last, MF, Reg);
            }
            else
            {
                Last = BuildMI(MBB, MI.getIterator(), MI.getDebugLoc(), TII.get(Opc));
                Last->setFlags(MI.getFlags());
                addRegister(*Last, MF, Reg);
            }
            MI.eraseFromParent();
            Changed = true;
        }
    }
    return Changed;
}

FunctionPass *llvm::createEmex64ShortFormsPass()
{
    return new Emex64ShortForms();
}
