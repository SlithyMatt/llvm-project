//===-- R88LegalizerInfo.cpp - Rocket88 legalization ----------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Values are 8 or 16 bits (s1 is a byte holding 0 or 1). Wider integers
// are split into 16-bit pieces, with the carries of additions passed from
// piece to piece. Multiplication, division and floating point are calls to
// the libgcc-named routines in r88rt (r88-backends' runtime/).
//
//===----------------------------------------------------------------------===//

#include "R88LegalizerInfo.h"
#include "R88MachineFunctionInfo.h"
#include "R88Subtarget.h"
#include "llvm/CodeGen/GlobalISel/GenericMachineInstrs.h"
#include "llvm/CodeGen/GlobalISel/LegalizerHelper.h"
#include "llvm/CodeGen/GlobalISel/MachineIRBuilder.h"
#include "llvm/CodeGen/GlobalISel/Utils.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/TargetOpcodes.h"
#include "llvm/IR/Intrinsics.h"

#include <numeric>

using namespace llvm;
using namespace TargetOpcode;

R88LegalizerInfo::R88LegalizerInfo(const R88Subtarget &ST) {
  const LLT s1 = LLT::scalar(1);
  const LLT s8 = LLT::scalar(8);
  const LLT s16 = LLT::scalar(16);
  const LLT s32 = LLT::scalar(32);
  const LLT s64 = LLT::scalar(64);
  const LLT p0 = LLT::pointer(0, 16);

  getActionDefinitionsBuilder({G_IMPLICIT_DEF, G_FREEZE, G_PHI})
      .legalFor({s8, s16, p0})
      .scalarize(0)
      .widenScalarToNextPow2(0)
      .clampScalar(0, s8, s16);

  getActionDefinitionsBuilder(G_CONSTANT)
      .scalarize(0)
      .legalFor({s8, s16, p0})
      .widenScalarToNextPow2(0)
      .clampScalar(0, s8, s16);
  // Floating point is in software, so a float constant is its bits
  getActionDefinitionsBuilder(G_FCONSTANT).custom();
  getActionDefinitionsBuilder(G_PREFETCH).custom();
  getActionDefinitionsBuilder(G_TRAP).custom();

  getActionDefinitionsBuilder({G_ADD, G_SUB, G_AND, G_OR, G_XOR})
      .scalarize(0)
      .legalFor({s8, s16})
      .widenScalarToNextPow2(0)
      .clampScalar(0, s8, s16);

  getActionDefinitionsBuilder({G_UADDO, G_UADDE, G_USUBO, G_USUBE})
      .legalFor({{s16, s1}})
      .clampScalar(0, s16, s16);
  getActionDefinitionsBuilder({G_SADDO, G_SADDE, G_SSUBO, G_SSUBE, G_UADDSAT,
                               G_SADDSAT, G_USUBSAT, G_SSUBSAT, G_UMULO,
                               G_SMULO})
      .scalarize(0)
      .lower();
  // The high half of a product. Not lowered as LLVM would, to a multiply
  // twice as wide: narrowing that makes a high half again, endlessly.
  getActionDefinitionsBuilder({G_UMULH, G_SMULH})
      .scalarize(0)
      .custom();

  getActionDefinitionsBuilder({G_MUL, G_SDIV, G_UDIV, G_SREM, G_UREM})
      .scalarize(0)
      .customFor({s16})
      .libcallFor({s32, s64})
      .widenScalarToNextPow2(0)
      .clampScalar(0, s16, s64);
  getActionDefinitionsBuilder({G_SDIVREM, G_UDIVREM})
      .scalarize(0)
      .lower();

  // 32- and 64-bit shifts: by whole bytes, inline; otherwise a call
  // (__ashlsi3, ...), which is far smaller than doing it bit by bit
  getActionDefinitionsBuilder({G_SHL, G_LSHR, G_ASHR})
      .scalarize(0)
      .legalFor({{s8, s8}, {s16, s8}})
      .clampScalar(1, s8, s8)
      .customFor({{s32, s8}, {s64, s8}})
      .widenScalarToNextPow2(0)
      .clampScalar(0, s8, s64);
  // Leading zeros of 32 and 64 bits: __clzsi2 and __clzdi2
  getActionDefinitionsBuilder(G_CTLZ_ZERO_POISON)
      .scalarize(0)
      .customFor({{s32, s32}, {s64, s64}})
      .lower();
  getActionDefinitionsBuilder({G_ROTL, G_ROTR, G_FSHL, G_FSHR, G_SEXT_INREG,
                               G_ABS, G_SMIN, G_SMAX, G_UMIN, G_UMAX, G_BSWAP,
                               G_BITREVERSE, G_CTLZ, G_CTTZ, G_CTTZ_ZERO_POISON,
                               G_CTPOP, G_SCMP, G_UCMP})
      .scalarize(0)
      .lower();

  getActionDefinitionsBuilder(G_ICMP)
      .scalarize(0)
      .legalFor({{s1, s8}, {s1, s16}, {s1, p0}})
      .clampScalar(0, s1, s1)
      .widenScalarToNextPow2(1)
      .clampScalar(1, s8, s16);

  getActionDefinitionsBuilder(G_SELECT)
      .scalarize(0)
      .legalFor({{s8, s1}, {s16, s1}, {p0, s1}})
      .clampScalar(1, s1, s1)
      .widenScalarToNextPow2(0)
      .clampScalar(0, s8, s16);

  getActionDefinitionsBuilder(G_BRCOND).legalFor({s1}).clampScalar(0, s1, s1);
  getActionDefinitionsBuilder(G_BR).legalIf([](const LegalityQuery &) { return true; });
  getActionDefinitionsBuilder(G_BRINDIRECT).legalFor({p0});

  getActionDefinitionsBuilder({G_ZEXT, G_SEXT, G_ANYEXT})
      .scalarize(0)
      .legalFor({{s8, s1}, {s16, s1}, {s16, s8}})
      .clampScalar(0, s8, s16)
      .clampScalar(1, s1, s8);
  getActionDefinitionsBuilder(G_TRUNC)
      .scalarize(0)
      .legalFor({{s1, s8}, {s1, s16}, {s8, s16}})
      .customIf([](const LegalityQuery &Q) {
        return Q.Types[1].getSizeInBits() > 16;
      });

  // Merges of bits (from bitfields) are built in a word; others combine
  // away against their unmerges
  getActionDefinitionsBuilder(G_MERGE_VALUES)
      .legalFor({{s16, s8}})
      .widenScalarIf(
          [](const LegalityQuery &Q) {
            return Q.Types[0].isScalar() && Q.Types[1].getSizeInBits() < 8;
          },
          LegalizeMutations::changeTo(1, s16));
  // Byte-aligned pieces of odd-sized scalars (an i24, say) go byte by byte
  getActionDefinitionsBuilder({G_EXTRACT, G_INSERT})
      .customIf([](const LegalityQuery &Q) {
        return Q.Types[0].isScalar() && Q.Types[1].isScalar() &&
               Q.Types[0].getSizeInBits() % 8 == 0 &&
               Q.Types[1].getSizeInBits() % 8 == 0;
      });
  getActionDefinitionsBuilder(G_UNMERGE_VALUES).legalFor({{s8, s16}});
  // Vectors (GCC's generic vectors, and the small ones SROA makes of unions
  // of bytes) become their elements: the operations above scalarize them,
  // and these take them apart and put them together, through the stack
  // when an index isn't a constant
  getActionDefinitionsBuilder({G_SHUFFLE_VECTOR, G_CONCAT_VECTORS}).lower();
  getActionDefinitionsBuilder({G_INSERT_VECTOR_ELT, G_EXTRACT_VECTOR_ELT})
      .lower();
  getActionDefinitionsBuilder(G_BITCAST).lowerIf([](const LegalityQuery &Q) {
    return Q.Types[0].isVector() || Q.Types[1].isVector();
  });

  getActionDefinitionsBuilder(G_DYN_STACKALLOC).legalFor({{p0, s16}});
  getActionDefinitionsBuilder({G_STACKSAVE, G_STACKRESTORE}).legalFor({p0});

  getActionDefinitionsBuilder({G_LOAD, G_STORE})
      .scalarize(0)
      .legalForTypesWithMemDesc({{s8, p0, s8, 1},
                                 {s16, p0, s16, 1},
                                 {p0, p0, p0, 1}})
      .clampScalar(0, s8, s16)
      .lower();
  getActionDefinitionsBuilder({G_ZEXTLOAD, G_SEXTLOAD}).lower();

  getActionDefinitionsBuilder(G_PTR_ADD)
      .legalFor({{p0, s16}})
      .clampScalar(1, s16, s16);
  getActionDefinitionsBuilder(G_PTRTOINT)
      .legalFor({{s16, p0}})
      .clampScalar(0, s16, s16);
  getActionDefinitionsBuilder(G_INTTOPTR)
      .legalFor({{p0, s16}})
      .clampScalar(1, s16, s16);
  getActionDefinitionsBuilder({G_FRAME_INDEX, G_GLOBAL_VALUE, G_BLOCK_ADDR})
      .legalFor({p0});
  // __builtin_align_up and the like: the mask on the pointer's value
  getActionDefinitionsBuilder(G_PTRMASK)
      .customFor({{p0, s16}})
      .clampScalar(1, s16, s16);

  getActionDefinitionsBuilder({G_MEMCPY, G_MEMMOVE}).libcall();
  getActionDefinitionsBuilder(G_MEMSET).custom();
  getActionDefinitionsBuilder(G_VASTART).custom();

  // Floating point, in software
  getActionDefinitionsBuilder({G_FADD, G_FSUB, G_FMUL, G_FDIV, G_FREM, G_FPOW,
                               G_FMA})
      .scalarize(0)
      .libcallFor({s32, s64});
  getActionDefinitionsBuilder({G_FNEG, G_FABS, G_FCOPYSIGN})
      .scalarize(0)
      .lower();
  // libm's functions, which Clang turns into intrinsics: calls to them
  getActionDefinitionsBuilder(
      {G_FEXP,   G_FEXP2,     G_FEXP10,   G_FLOG,  G_FLOG2,  G_FLOG10,
       G_FSIN,   G_FCOS,      G_FTAN,     G_FASIN, G_FACOS,  G_FATAN,
       G_FATAN2, G_FSINH,     G_FCOSH,    G_FTANH, G_FCEIL,  G_FFLOOR,
       G_FSQRT,  G_FRINT,     G_FNEARBYINT,        G_FMINNUM, G_FMAXNUM,
       G_INTRINSIC_TRUNC, G_INTRINSIC_ROUND, G_INTRINSIC_ROUNDEVEN})
      .scalarize(0)
      .libcallFor({s32, s64});
  getActionDefinitionsBuilder({G_FPOWI, G_FLDEXP})
      .scalarize(0)
      .libcallFor({{s32, s16}, {s64, s16}});
  // isnan() and the like, on the bits
  getActionDefinitionsBuilder(G_IS_FPCLASS)
      .scalarize(0)
      .lower();
  getActionDefinitionsBuilder(G_FCMP)
      .scalarize(0)
      .libcallFor({{s1, s32}, {s1, s64}})
      .clampScalar(0, s1, s1);
  getActionDefinitionsBuilder(G_FPEXT)
      .scalarize(0)
      .libcallFor({{s64, s32}});
  getActionDefinitionsBuilder(G_FPTRUNC)
      .scalarize(0)
      .libcallFor({{s32, s64}});
  getActionDefinitionsBuilder({G_FPTOSI, G_FPTOUI})
      .scalarize(0)
      .libcallFor({{s32, s32}, {s32, s64}, {s64, s32}, {s64, s64}})
      .widenScalarToNextPow2(0)
      .clampScalar(0, s32, s64);
  getActionDefinitionsBuilder({G_SITOFP, G_UITOFP})
      .scalarize(0)
      .libcallFor({{s32, s32}, {s32, s64}, {s64, s32}, {s64, s64}})
      .widenScalarToNextPow2(1)
      .clampScalar(1, s32, s64);
}

bool R88LegalizerInfo::legalizeCustom(LegalizerHelper &Helper,
                                      MachineInstr &MI,
                                      LostDebugLocObserver &LocObserver) const {
  MachineIRBuilder &B = Helper.MIRBuilder;
  MachineFunction &MF = B.getMF();
  switch (MI.getOpcode()) {
  case G_VASTART: {
    // va_list is a pointer to the next variadic argument, on the stack
    auto *FI = MF.getInfo<R88MachineFunctionInfo>();
    auto Addr = B.buildFrameIndex(LLT::pointer(0, 16), FI->getVarArgsFrameIndex());
    B.buildStore(Addr, MI.getOperand(0).getReg(), **MI.memoperands_begin());
    MI.eraseFromParent();
    return true;
  }
  case G_PTRMASK: {
    const LLT s16 = LLT::scalar(16);
    auto Int = B.buildPtrToInt(s16, MI.getOperand(1).getReg());
    auto Masked = B.buildAnd(s16, Int, MI.getOperand(2).getReg());
    B.buildIntToPtr(MI.getOperand(0).getReg(), Masked);
    MI.eraseFromParent();
    return true;
  }
  case G_SHL:
  case G_LSHR:
  case G_ASHR: {
    MachineRegisterInfo &MRI = *B.getMRI();
    Register D = MI.getOperand(0).getReg(), X = MI.getOperand(1).getReg(),
             N = MI.getOperand(2).getReg();
    LLT Ty = MRI.getType(D);
    // (the count may be a truncated constant, once it is narrowed to 8 bits)
    if (auto K = getIConstantVRegValWithLookThrough(N, MRI)) {
      unsigned W = Ty.getSizeInBits();
      uint64_t Amt = K->Value.getZExtValue();
      if (Amt < W && Amt % 8 == 0) {
        // Whole bytes: they only move over
        const LLT s8 = LLT::scalar(8), s16 = LLT::scalar(16);
        unsigned NB = W / 8, M = Amt / 8;
        SmallVector<Register, 8> In, Out;
        auto Halves16 = B.buildUnmerge(s16, X);
        for (unsigned H = 0; H != NB / 2; ++H) {
          auto Bytes = B.buildUnmerge(s8, Halves16.getReg(H));
          In.push_back(Bytes.getReg(0));
          In.push_back(Bytes.getReg(1));
        }
        Register Fill;
        if (MI.getOpcode() == G_ASHR)
          Fill = B.buildAShr(s8, In[NB - 1], B.buildConstant(s8, 7))
                     .getReg(0);
        else
          Fill = B.buildConstant(s8, 0).getReg(0);
        SmallVector<Register, 4> Halves;
        for (unsigned I = 0; I != NB; ++I) {
          int From = MI.getOpcode() == G_SHL ? int(I) - int(M) : int(I + M);
          Out.push_back(From >= 0 && From < int(NB) ? In[From] : Fill);
          if (I % 2)
            Halves.push_back(
                B.buildMergeLikeInstr(s16, {Out[I - 1], Out[I]}).getReg(0));
        }
        B.buildMergeLikeInstr(D, Halves);
        MI.eraseFromParent();
        return true;
      }
      // Otherwise a call is far smaller than doing it bit by bit
    }
    bool Wide = Ty.getSizeInBits() == 64;
    const char *Name = MI.getOpcode() == G_SHL    ? (Wide ? "__ashldi3" : "__ashlsi3")
                       : MI.getOpcode() == G_LSHR ? (Wide ? "__lshrdi3" : "__lshrsi3")
                                                  : (Wide ? "__ashrdi3" : "__ashrsi3");
    LLVMContext &Ctx = MF.getFunction().getContext();
    Type *T = IntegerType::get(Ctx, Ty.getSizeInBits());
    Type *Int = IntegerType::get(Ctx, 16);
    // The count is an int, as libgcc's word-sized shift_count_type
    Register N16 = B.buildZExt(LLT::scalar(16), N).getReg(0);
    if (Helper.createLibcall(Name, {D, T, 0}, {{X, T, 0}, {N16, Int, 1}},
                             CallingConv::C, LocObserver, &MI) !=
        LegalizerHelper::Legalized)
      return false;
    MI.eraseFromParent();
    return true;
  }
  case G_CTLZ_ZERO_POISON: {
    MachineRegisterInfo &MRI = *B.getMRI();
    Register D = MI.getOperand(0).getReg(), X = MI.getOperand(1).getReg();
    unsigned W = MRI.getType(X).getSizeInBits();
    LLVMContext &Ctx = MF.getFunction().getContext();
    Type *Int = IntegerType::get(Ctx, 16);
    // libgcc's __clzsi2 and __clzdi2 return an int
    Register R = MRI.createGenericVirtualRegister(LLT::scalar(16));
    if (Helper.createLibcall(W == 64 ? "__clzdi2" : "__clzsi2", {R, Int, 0},
                             {{X, IntegerType::get(Ctx, W), 0}},
                             CallingConv::C, LocObserver, &MI) !=
        LegalizerHelper::Legalized)
      return false;
    B.buildZExt(D, R);
    MI.eraseFromParent();
    return true;
  }
  case G_UMULH:
  case G_SMULH: {
    Register D = MI.getOperand(0).getReg(), L = MI.getOperand(1).getReg(),
             R = MI.getOperand(2).getReg();
    MachineRegisterInfo &MRI = *B.getMRI();
    bool Signed = MI.getOpcode() == G_SMULH;
    unsigned W = MRI.getType(D).getSizeInBits();
    const LLT s8 = LLT::scalar(8), T = LLT::scalar(W);
    if (W <= 32) {
      // The double-width product's top half
      const LLT T2 = LLT::scalar(2 * W);
      auto Ext = [&](Register V) {
        return Signed ? B.buildSExt(T2, V) : B.buildZExt(T2, V);
      };
      auto P = B.buildMul(T2, Ext(L), Ext(R));
      B.buildTrunc(D, B.buildLShr(T2, P, B.buildConstant(s8, W)));
    } else if (W == 64) {
      // Schoolbook on 32-bit halves, each product a 64-bit multiply
      auto C32 = B.buildConstant(s8, 32);
      auto Lo32 = B.buildConstant(T, 0xFFFFFFFFull);
      auto Lo = [&](Register V) { return B.buildAnd(T, V, Lo32); };
      auto Hi = [&](Register V) { return B.buildLShr(T, V, C32); };
      Register A0 = Lo(L).getReg(0), A1 = Hi(L).getReg(0);
      Register B0 = Lo(R).getReg(0), B1 = Hi(R).getReg(0);
      auto P00 = B.buildMul(T, A0, B0), P01 = B.buildMul(T, A0, B1);
      auto P10 = B.buildMul(T, A1, B0), P11 = B.buildMul(T, A1, B1);
      auto Mid = B.buildAdd(T, B.buildAdd(T, Hi(P00.getReg(0)),
                                          Lo(P01.getReg(0))),
                            Lo(P10.getReg(0)));
      auto H = B.buildAdd(T,
                          B.buildAdd(T, P11, Hi(P01.getReg(0))),
                          B.buildAdd(T, Hi(P10.getReg(0)), Hi(Mid.getReg(0))));
      if (!Signed) {
        B.buildCopy(D, H);
      } else {
        // As signed, a negative operand is the unsigned one less 2^64:
        // take the other operand off the high half for each
        auto Zero = B.buildConstant(T, 0);
        const LLT s1 = LLT::scalar(1);
        auto LNeg = B.buildICmp(CmpInst::ICMP_SLT, s1, L, Zero);
        auto RNeg = B.buildICmp(CmpInst::ICMP_SLT, s1, R, Zero);
        auto H1 = B.buildSub(T, H, B.buildSelect(T, LNeg, R, Zero));
        B.buildSub(D, H1, B.buildSelect(T, RNeg, L, Zero));
      }
    } else {
      return false;
    }
    MI.eraseFromParent();
    return true;
  }
  case G_FCONSTANT: {
    const APFloat &F = MI.getOperand(1).getFPImm()->getValueAPF();
    B.buildConstant(MI.getOperand(0).getReg(), F.bitcastToAPInt());
    MI.eraseFromParent();
    return true;
  }
  case G_PREFETCH:
    MI.eraseFromParent();
    return true;
  case G_TRAP: {
    // There is no trap instruction: abort
    Type *Void = Type::getVoidTy(MF.getFunction().getContext());
    if (Helper.createLibcall("abort", {{}, Void, 0}, {}, CallingConv::C,
                             LocObserver, &MI) != LegalizerHelper::Legalized)
      return false;
    MI.eraseFromParent();
    return true;
  }
  case G_EXTRACT:
  case G_INSERT: {
    // Unmerge into bytes, pick or replace the ones at the offset, merge
    MachineRegisterInfo &MRI = *B.getMRI();
    const LLT S8 = LLT::scalar(8);
    bool Insert = MI.getOpcode() == G_INSERT;
    Register D = MI.getOperand(0).getReg(), S = MI.getOperand(1).getReg();
    unsigned Off = MI.getOperand(Insert ? 3 : 2).getImm();
    if (Off % 8)
      return false;
    auto Bytes = [&](Register R) {
      SmallVector<Register, 16> V;
      if (MRI.getType(R).getSizeInBits() == 8) {
        V.push_back(R);
      } else {
        auto U = B.buildUnmerge(S8, R);
        for (unsigned I = 0, E = U->getNumOperands() - 1; I != E; ++I)
          V.push_back(U.getReg(I));
      }
      return V;
    };
    SmallVector<Register, 16> Src = Bytes(S), Out;
    if (Insert) {
      SmallVector<Register, 16> Ins = Bytes(MI.getOperand(2).getReg());
      if (Off / 8 + Ins.size() > Src.size())
        return false;
      Out = Src;
      for (unsigned I = 0; I != Ins.size(); ++I)
        Out[Off / 8 + I] = Ins[I];
    } else {
      unsigned N = MRI.getType(D).getSizeInBits() / 8;
      if (Off / 8 + N > Src.size())
        return false;
      Out.assign(Src.begin() + Off / 8, Src.begin() + Off / 8 + N);
    }
    if (Out.size() == 1)
      B.buildCopy(D, Out[0]);
    else
      B.buildMergeLikeInstr(D, Out);
    MI.eraseFromParent();
    return true;
  }
  case G_MEMSET: {
    // memset's value is an int: in DD, not A as a byte would be
    MachineRegisterInfo &MRI = *B.getMRI();
    Register V = MI.getOperand(1).getReg();
    if (MRI.getType(V).getSizeInBits() < 16) {
      Register W = B.buildAnyExt(LLT::scalar(16), V).getReg(0);
      MI.getOperand(1).setReg(W);
    }
    if (Helper.createMemLibcall(MRI, MI, LocObserver) !=
        LegalizerHelper::Legalized)
      return false;
    MI.eraseFromParent();
    return true;
  }
  case G_TRUNC: {
    // From more than 16 bits: the low piece of the source
    Register D = MI.getOperand(0).getReg(), S = MI.getOperand(1).getReg();
    MachineRegisterInfo &MRI = *B.getMRI();
    unsigned DBits = MRI.getType(D).getSizeInBits();
    unsigned SBits = MRI.getType(S).getSizeInBits();
    unsigned Piece = std::gcd(DBits, SBits);
    if (Piece >= 8) {
      // Whole pieces: the low DBits / Piece of them
      auto U = B.buildUnmerge(LLT::scalar(Piece), S);
      if (Piece == DBits) {
        B.buildCopy(D, U.getReg(0));
      } else {
        SmallVector<Register, 16> Low;
        for (unsigned I = 0; I != DBits / Piece; ++I)
          Low.push_back(U.getReg(I));
        B.buildMergeLikeInstr(D, Low);
      }
    } else {
      // Fewer bits than a byte, or not whole bytes: from the low byte or
      // word
      Piece = DBits <= 8 ? 8 : 16;
      if (DBits > 16)
        return false;
      auto U = B.buildUnmerge(LLT::scalar(Piece), S);
      B.buildTrunc(D, U.getReg(0));
    }
    MI.eraseFromParent();
    return true;
  }
  case G_MUL:
  case G_SDIV:
  case G_UDIV:
  case G_SREM:
  case G_UREM: {
    Register D = MI.getOperand(0).getReg(), L = MI.getOperand(1).getReg(),
             R = MI.getOperand(2).getReg();
    MachineRegisterInfo &MRI = *B.getMRI();
    // Multiplying by a power of 2 (array indexing, mostly) is a shift
    if (MI.getOpcode() == G_MUL) {
      for (int K = 0; K != 2; ++K) {
        auto C = getIConstantVRegVal(K ? L : R, MRI);
        if (C && C->isPowerOf2()) {
          B.buildShl(D, K ? R : L,
                     B.buildConstant(LLT::scalar(8), C->logBase2()));
          MI.eraseFromParent();
          return true;
        }
      }
    }
    RTLIB::Libcall LC;
    switch (MI.getOpcode()) {
    case G_MUL:
      LC = RTLIB::MUL_I16;
      break;
    case G_SDIV:
      LC = RTLIB::SDIV_I16;
      break;
    case G_UDIV:
      LC = RTLIB::UDIV_I16;
      break;
    case G_SREM:
      LC = RTLIB::SREM_I16;
      break;
    default:
      LC = RTLIB::UREM_I16;
      break;
    }
    Type *Ty = IntegerType::get(MF.getFunction().getContext(), 16);
    if (Helper.createLibcall(LC, {D, Ty, 0}, {{L, Ty, 0}, {R, Ty, 1}},
                             LocObserver, &MI) !=
        LegalizerHelper::Legalized)
      return false;
    MI.eraseFromParent();
    return true;
  }
  default:
    return false;
  }
}

bool R88LegalizerInfo::legalizeIntrinsic(LegalizerHelper &Helper,
                                         MachineInstr &MI) const {
  MachineIRBuilder &B = Helper.MIRBuilder;
  switch (cast<GIntrinsic>(MI).getIntrinsicID()) {
  case Intrinsic::vacopy: {
    // va_list is a pointer: copy it
    const LLT p0 = LLT::pointer(0, 16);
    MachineFunction &MF = B.getMF();
    Register Dst = MI.getOperand(1).getReg(), Src = MI.getOperand(2).getReg();
    auto *LoadMMO = MF.getMachineMemOperand(MachinePointerInfo(),
                                            MachineMemOperand::MOLoad, p0,
                                            Align(1));
    auto *StoreMMO = MF.getMachineMemOperand(MachinePointerInfo(),
                                             MachineMemOperand::MOStore, p0,
                                             Align(1));
    B.buildStore(B.buildLoad(p0, Src, *LoadMMO), Dst, *StoreMMO);
    MI.eraseFromParent();
    return true;
  }
  case Intrinsic::frameaddress:
  case Intrinsic::returnaddress: {
    // Depth 0 is this function's own: the frame address is the CFA, the
    // value SP had before the JSR, and the return address is the word the
    // JSR pushed just below it. Frames keep no chain to deeper callers, so
    // those are null, which ends a walk up the stack.
    const LLT p0 = LLT::pointer(0, 16);
    MachineFunction &MF = B.getMF();
    MachineFrameInfo &MFI = MF.getFrameInfo();
    Register Dst = MI.getOperand(0).getReg();
    bool Frame = cast<GIntrinsic>(MI).getIntrinsicID() == Intrinsic::frameaddress;
    if (MI.getOperand(2).getImm() != 0) {
      B.buildConstant(Dst, 0);
    } else if (Frame) {
      MFI.setFrameAddressIsTaken(true);
      B.buildFrameIndex(Dst, MFI.CreateFixedObject(1, 2, /*IsImmutable=*/true));
    } else {
      MFI.setReturnAddressIsTaken(true);
      int FI = MFI.CreateFixedObject(2, 0, /*IsImmutable=*/true);
      auto *MMO = MF.getMachineMemOperand(
          MachinePointerInfo::getFixedStack(MF, FI), MachineMemOperand::MOLoad,
          p0, Align(1));
      B.buildLoad(Dst, B.buildFrameIndex(p0, FI), *MMO);
    }
    MI.eraseFromParent();
    return true;
  }
  default:
    return LegalizerInfo::legalizeIntrinsic(Helper, MI);
  }
}
