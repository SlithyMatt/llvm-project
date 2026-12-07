//===-- R88LowerFar.cpp - Far pointers to calls ---------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// __far pointers (address space 1) are 32-bit linear addresses: page *
// $2000 + offset (DESIGN.md 7.3). The CPU reaches far memory only by
// mapping its page, which the runtime's __far_read8/16/32 and
// __far_write8/16/32 do. This pass, before instruction selection, turns
// every far pointer value into an i32 and every access through one into a
// call, so that the rest of code generation never sees a far pointer.
//
// - The address of a far global is loaded from a constant word holding it
//   (assembled as R_R88_32), since no instruction can hold 32 bits.
// - Clang passes and returns far pointers as i32 (they are 32-bit
//   arguments, ABI.md 3.1), so none are function arguments here.
// - Far globals go in .far.rodata or .far.data, which the linker script
//   places at their linear addresses.
//
//===----------------------------------------------------------------------===//

#include "R88.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/ReplaceConstant.h"
#include "llvm/Pass.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Analysis/Utils/Local.h"

using namespace llvm;

#define DEBUG_TYPE "r88-lower-far"

namespace {

constexpr unsigned FarAS = 1;

bool isFar(const Value *V) {
  auto *PT = dyn_cast<PointerType>(V->getType());
  return PT && PT->getAddressSpace() == FarAS;
}

class R88LowerFar : public FunctionPass {
  Module *M = nullptr;
  const DataLayout *DL = nullptr;
  Type *I32 = nullptr;
  DenseMap<Value *, Value *> Addr; // Far pointer -> its i32
  DenseMap<Constant *, GlobalVariable *> Words;

public:
  static char ID;
  R88LowerFar() : FunctionPass(ID) {}
  StringRef getPassName() const override { return "Rocket88 far pointers"; }

  bool doInitialization(Module &Mod) override {
    bool Changed = false;
    for (GlobalVariable &G : Mod.globals())
      if (G.getAddressSpace() == FarAS && !G.hasSection() &&
          !G.isDeclaration()) {
        G.setSection(G.isConstant() ? ".far.rodata" : ".far.data");
        Changed = true;
      }
    return Changed;
  }

  bool runOnFunction(Function &F) override;

private:
  Value *addrOf(Value *P, Instruction *Before);
  Value *addrOfInst(Instruction *I);
  Value *read(IRBuilder<> &B, Value *A, Type *Ty);
  void write(IRBuilder<> &B, Value *A, Value *V, Instruction *Before);
  FunctionCallee helper(StringRef Name, Type *Ret, ArrayRef<Type *> Args) {
    return M->getOrInsertFunction(Name, FunctionType::get(Ret, Args, false));
  }
};

} // namespace

char R88LowerFar::ID = 0;

FunctionPass *llvm::createR88LowerFarPass() { return new R88LowerFar(); }

// The i32 of far pointer P, computed before Before when it is not an
// instruction
Value *R88LowerFar::addrOf(Value *P, Instruction *Before) {
  if (Value *A = Addr.lookup(P))
    return A;
  Value *A;
  if (auto *C = dyn_cast<Constant>(P)) {
    if (C->isNullValue() || isa<UndefValue>(C)) {
      A = isa<UndefValue>(C) ? (Value *)UndefValue::get(I32)
                             : ConstantInt::get(I32, 0);
      return A; // Not cached: constants are shared between functions
    }
    // A symbol's address: from a constant word
    GlobalVariable *&W = Words[C];
    if (!W)
      W = new GlobalVariable(*M, I32, true, GlobalValue::PrivateLinkage,
                             ConstantExpr::getPtrToInt(C, I32),
                             "__r88_far_addr");
    IRBuilder<> B(Before);
    return B.CreateLoad(I32, W);
  } else if (auto *I = dyn_cast<Instruction>(P)) {
    A = addrOfInst(I);
  } else {
    report_fatal_error("R88: a far pointer argument (Clang passes them as "
                       "integers)");
  }
  Addr[P] = A;
  return A;
}

Value *R88LowerFar::addrOfInst(Instruction *I) {
  if (auto *Phi = dyn_cast<PHINode>(I)) {
    // Made first, so that a loop through it finds it
    auto *N = PHINode::Create(I32, Phi->getNumIncomingValues(), "far",
                              Phi->getIterator());
    Addr[I] = N;
    for (unsigned K = 0, E = Phi->getNumIncomingValues(); K != E; ++K) {
      BasicBlock *BB = Phi->getIncomingBlock(K);
      N->addIncoming(addrOf(Phi->getIncomingValue(K), BB->getTerminator()),
                     BB);
    }
    return N;
  }
  IRBuilder<> B(I);
  if (auto *ITP = dyn_cast<IntToPtrInst>(I))
    return B.CreateZExtOrTrunc(ITP->getOperand(0), I32);
  if (auto *ASC = dyn_cast<AddrSpaceCastInst>(I)) {
    Value *S = ASC->getOperand(0);
    if (isFar(S))
      return addrOf(S, I);
    // A near pointer as a far one: the flat mapping (the main bank)
    return B.CreateZExt(B.CreatePtrToInt(S, B.getInt16Ty()), I32);
  }
  if (auto *GEP = dyn_cast<GetElementPtrInst>(I)) {
    Value *Base = addrOf(GEP->getPointerOperand(), I);
    Value *Off = emitGEPOffset(&B, *DL, cast<GEPOperator>(GEP));
    return B.CreateAdd(Base, B.CreateSExtOrTrunc(Off, I32));
  }
  if (auto *S = dyn_cast<SelectInst>(I))
    return B.CreateSelect(S->getCondition(), addrOf(S->getTrueValue(), I),
                          addrOf(S->getFalseValue(), I));
  if (auto *L = dyn_cast<LoadInst>(I)) {
    // A far pointer kept in memory
    Value *P = L->getPointerOperand();
    if (isFar(P))
      return read(B, addrOf(P, I), I32);
    auto *N = B.CreateLoad(I32, P, L->isVolatile());
    N->setAlignment(L->getAlign());
    return N;
  }
  // Anything else that makes one (a call, say): its bits after it
  B.SetInsertPoint(I->getNextNode());
  return B.CreatePtrToInt(I, I32);
}

// A value of type Ty from far address A
Value *R88LowerFar::read(IRBuilder<> &B, Value *A, Type *Ty) {
  unsigned Bits = DL->getTypeStoreSizeInBits(Ty);
  Type *IntTy = B.getIntNTy(Bits);
  Value *V;
  switch (Bits) {
  case 8:
    V = B.CreateCall(helper("__far_read8", B.getInt8Ty(), {I32}), {A});
    break;
  case 16:
    V = B.CreateCall(helper("__far_read16", B.getInt16Ty(), {I32}), {A});
    break;
  case 32:
    V = B.CreateCall(helper("__far_read32", I32, {I32}), {A});
    break;
  case 64: {
    FunctionCallee R = helper("__far_read32", I32, {I32});
    Value *Lo = B.CreateZExt(B.CreateCall(R, {A}), IntTy);
    Value *Hi =
        B.CreateZExt(B.CreateCall(R, {B.CreateAdd(A, B.getInt32(4))}), IntTy);
    V = B.CreateOr(Lo, B.CreateShl(Hi, 32));
    break;
  }
  default:
    report_fatal_error("R88: a far load of this size is not supported yet");
  }
  if (Ty->isPointerTy()) {
    if (Ty->getPointerAddressSpace() == FarAS)
      return V; // Callers keep far pointers as their i32
    return B.CreateIntToPtr(V, Ty);
  }
  if (Ty->isIntegerTy(1))
    return B.CreateTrunc(V, Ty);
  return Ty == IntTy ? V : B.CreateBitCast(V, Ty);
}

// Store V at far address A
void R88LowerFar::write(IRBuilder<> &B, Value *A, Value *V,
                        Instruction *Before) {
  Type *Ty = V->getType();
  unsigned Bits = DL->getTypeStoreSizeInBits(Ty);
  Type *IntTy = B.getIntNTy(Bits);
  if (Ty->isPointerTy())
    V = isFar(V) ? addrOf(V, Before) : B.CreatePtrToInt(V, IntTy);
  else if (Ty->isIntegerTy(1))
    V = B.CreateZExt(V, IntTy);
  else if (Ty != IntTy)
    V = B.CreateBitCast(V, IntTy);
  Type *Void = B.getVoidTy();
  switch (Bits) {
  case 8:
    B.CreateCall(helper("__far_write8", Void, {I32, B.getInt8Ty()}), {A, V});
    return;
  case 16:
    B.CreateCall(helper("__far_write16", Void, {I32, B.getInt16Ty()}), {A, V});
    return;
  case 32:
    B.CreateCall(helper("__far_write32", Void, {I32, I32}), {A, V});
    return;
  case 64: {
    FunctionCallee W = helper("__far_write32", Void, {I32, I32});
    B.CreateCall(W, {A, B.CreateTrunc(V, I32)});
    B.CreateCall(W, {B.CreateAdd(A, B.getInt32(4)),
                     B.CreateTrunc(B.CreateLShr(V, 32), I32)});
    return;
  }
  default:
    report_fatal_error("R88: a far store of this size is not supported yet");
  }
}

bool R88LowerFar::runOnFunction(Function &F) {
  M = F.getParent();
  DL = &M->getDataLayout();
  I32 = Type::getInt32Ty(M->getContext());
  Addr.clear();

  // Constant expressions on far globals (ptrtoint, a GEP, a compare)
  // become instructions, so that the far pointers in them are seen
  SmallVector<Constant *, 8> FarGlobals;
  for (GlobalValue &G : M->global_values())
    if (G.getAddressSpace() == FarAS)
      FarGlobals.push_back(&G);
  bool Expanded = !FarGlobals.empty() &&
                  convertUsersOfConstantsToInstructions(FarGlobals, &F,
                                                        /*RemoveDead=*/false);

  // What uses a far pointer, in order
  SmallVector<Instruction *, 32> Users;
  for (BasicBlock &BB : F)
    for (Instruction &I : BB) {
      bool Uses = isFar(&I);
      for (Value *Op : I.operands())
        Uses |= isFar(Op);
      if (Uses)
        Users.push_back(&I);
    }
  if (Users.empty())
    return Expanded;

  SmallVector<Instruction *, 32> Dead;
  for (Instruction *I : Users) {
    IRBuilder<> B(I);
    if (auto *L = dyn_cast<LoadInst>(I)) {
      if (isFar(L->getPointerOperand()) && !isFar(L)) {
        L->replaceAllUsesWith(read(B, addrOf(L->getPointerOperand(), I),
                                   L->getType()));
        Dead.push_back(I);
      }
    } else if (auto *S = dyn_cast<StoreInst>(I)) {
      Value *P = S->getPointerOperand(), *V = S->getValueOperand();
      if (isFar(P)) {
        write(B, addrOf(P, I), V, I);
      } else {
        // A far pointer stored in near memory: its 4 bytes
        auto *N = B.CreateStore(addrOf(V, I), P, S->isVolatile());
        N->setAlignment(S->getAlign());
      }
      Dead.push_back(I);
    } else if (auto *C = dyn_cast<ICmpInst>(I)) {
      if (isFar(C->getOperand(0))) {
        C->replaceAllUsesWith(B.CreateICmp(C->getPredicate(),
                                           addrOf(C->getOperand(0), I),
                                           addrOf(C->getOperand(1), I)));
        Dead.push_back(I);
      }
    } else if (auto *PTI = dyn_cast<PtrToIntInst>(I)) {
      if (isFar(PTI->getOperand(0))) {
        PTI->replaceAllUsesWith(B.CreateZExtOrTrunc(
            addrOf(PTI->getOperand(0), I), PTI->getType()));
        Dead.push_back(I);
      }
    } else if (auto *ASC = dyn_cast<AddrSpaceCastInst>(I)) {
      if (isFar(ASC->getOperand(0)) && !isFar(ASC)) {
        // A far pointer as a near one: its offset in the flat mapping
        Value *A = addrOf(ASC->getOperand(0), I);
        ASC->replaceAllUsesWith(
            B.CreateIntToPtr(B.CreateTrunc(A, B.getInt16Ty()), ASC->getType()));
        Dead.push_back(I);
      }
    } else if (isa<MemIntrinsic>(I)) {
      for (Value *Op : I->operands())
        if (isFar(Op))
          report_fatal_error("R88: block copies of far data are not "
                             "supported yet");
    } else if (isa<CallBase>(I) || isa<ReturnInst>(I)) {
      for (Value *Op : I->operands())
        if (isFar(Op))
          report_fatal_error("R88: a far pointer passed or returned as a "
                             "pointer (Clang passes them as integers)");
    }
  }
  for (Instruction *I : Dead)
    I->eraseFromParent();

  // What made far pointers is now used only by others like it (a loop's
  // phi and its increment use each other), so they all go
  SmallVector<Instruction *, 16> Far;
  for (BasicBlock &BB : F)
    for (Instruction &I : BB)
      if (isFar(&I))
        Far.push_back(&I);
  for (Instruction *I : Far)
    for (User *U : I->users())
      if (!isFar(U))
        report_fatal_error("R88: a far pointer used in a way not supported "
                           "yet, in " + F.getName());
  for (Instruction *I : Far)
    I->dropAllReferences();
  for (Instruction *I : Far)
    I->eraseFromParent();
  return true;
}
