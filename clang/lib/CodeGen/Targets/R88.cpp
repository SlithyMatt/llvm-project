//===- R88.cpp - Rocket88 ABI information ---------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// How C values are passed (r88-backends' docs/ABI.md 3). The backend gives
// scalars their places; here, structs, unions and complex values become
// integers when they are small, and are passed by reference when not.
// Complex values, and vectors of integers of 1, 2, 4, 8 or 16 bytes, are
// integers of their size, as GCC gives them modes of their size; other
// vectors are structs.
//
//===----------------------------------------------------------------------===//

#include "ABIInfoImpl.h"
#include "TargetInfo.h"

using namespace clang;
using namespace clang::CodeGen;

namespace {

class R88ABIInfo : public DefaultABIInfo {
public:
  R88ABIInfo(CodeGenTypes &CGT) : DefaultABIInfo(CGT) {}

  bool isAggregate(QualType Ty) const {
    return (isAggregateTypeForABI(Ty) || Ty->isVectorType()) &&
           !isPassedAsInteger(Ty);
  }

  // A complex value, or a vector, that is passed as an integer of its size:
  // the real part, or the first element, in its low bytes
  bool isPassedAsInteger(QualType Ty) const {
    if (!Ty->isAnyComplexType()) {
      const auto *VT = Ty->getAs<VectorType>();
      if (!VT || !VT->getElementType()->isIntegerType())
        return false;
    }
    uint64_t Bits = getContext().getTypeSize(Ty);
    return Bits % 8 == 0 && Bits <= 128 && llvm::isPowerOf2_64(Bits);
  }

  llvm::Type *intOfBytes(uint64_t Bytes) const {
    return llvm::IntegerType::get(getVMContext(), Bytes * 8);
  }

  // An integer of 1, 2 or 4 bytes holds a struct of 1 to 4
  ABIArgInfo classifyReturnType(QualType Ty) const {
    if (Ty->isVoidType())
      return ABIArgInfo::getIgnore();
    // Results of up to 8 bytes are in registers (ABI.md 3.3)
    if (isPassedAsInteger(Ty)) {
      uint64_t Bytes = getContext().getTypeSize(Ty) / 8;
      if (Bytes <= 8)
        return ABIArgInfo::getDirect(intOfBytes(Bytes));
      return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace(),
                                     /*ByVal=*/false);
    }
    if (!isAggregate(Ty))
      return classifyScalar(Ty);
    if (isEmptyRecord(getContext(), Ty, true))
      return ABIArgInfo::getIgnore();
    uint64_t Bytes = getContext().getTypeSize(Ty) / 8;
    if (Bytes <= 4)
      return ABIArgInfo::getDirect(intOfBytes(Bytes == 3 ? 4 : Bytes));
    return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace(),
                                   /*ByVal=*/false);
  }

  // Structs of 1 or 2 bytes are integers; larger ones are copied by the
  // caller and passed by reference
  ABIArgInfo classifyArgumentType(QualType Ty) const {
    if (isPassedAsInteger(Ty))
      return ABIArgInfo::getDirect(
          intOfBytes(getContext().getTypeSize(Ty) / 8));
    if (!isAggregate(Ty))
      return classifyScalar(Ty);
    uint64_t Bytes = getContext().getTypeSize(Ty) / 8;
    if (Bytes == 0)
      return ABIArgInfo::getIgnore();
    if (Bytes <= 2)
      return ABIArgInfo::getDirect(intOfBytes(Bytes));
    return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace(),
                                   /*ByVal=*/false);
  }

  // The high byte of an 8-bit value in a 16-bit place is undefined, so
  // nothing is extended
  ABIArgInfo classifyScalar(QualType Ty) const {
    if (const auto *ED = Ty->getAsEnumDecl())
      Ty = ED->getIntegerType();
    // A far pointer is a 32-bit argument (ABI.md 3.1): an i32, which the
    // backend's far lowering also keeps it as
    if (Ty->isPointerType() &&
        getContext().getTargetAddressSpace(
            Ty->getPointeeType().getAddressSpace()) == 1)
      return ABIArgInfo::getDirect(llvm::Type::getInt32Ty(getVMContext()));
    if (const auto *EIT = Ty->getAs<BitIntType>())
      if (EIT->getNumBits() > 64)
        return getNaturalAlignIndirect(
            Ty, getDataLayout().getAllocaAddrSpace(), /*ByVal=*/false);
    return ABIArgInfo::getDirect();
  }

  void computeInfo(CGFunctionInfo &FI) const override {
    if (!getCXXABI().classifyReturnType(FI))
      FI.getReturnInfo() = classifyReturnType(FI.getReturnType());
    for (auto &I : FI.arguments())
      I.info = classifyArgumentType(I.type);
  }

  RValue EmitVAArg(CodeGenFunction &CGF, Address VAListAddr, QualType Ty,
                   AggValueSlot Slot) const override {
    // Variadic arguments are on the stack with no padding: va_list is a
    // char * to the next one
    return emitVoidPtrVAArg(CGF, VAListAddr, Ty,
                            classifyArgumentType(Ty).isIndirect(),
                            getContext().getTypeInfoInChars(Ty),
                            CharUnits::One(),
                            /*AllowHigherAlign=*/false, Slot);
  }
};

class R88TargetCodeGenInfo : public TargetCodeGenInfo {
public:
  R88TargetCodeGenInfo(CodeGenTypes &CGT)
      : TargetCodeGenInfo(std::make_unique<R88ABIInfo>(CGT)) {}

  // fixed and bank(P) name the function's section, which the bank packer
  // reads (DESIGN.md 7.2)
  void setTargetAttributes(const Decl *D, llvm::GlobalValue *GV,
                           CodeGen::CodeGenModule &M) const override {
    if (GV->isDeclaration())
      return;
    const auto *FD = dyn_cast_or_null<FunctionDecl>(D);
    if (!FD)
      return;
    auto *F = cast<llvm::Function>(GV);
    if (FD->hasAttr<R88FixedAttr>())
      F->setSection((".text.fixed." + F->getName()).str());
    else if (const auto *A = FD->getAttr<R88BankAttr>())
      F->setSection(
          (".text.bank" + llvm::Twine(A->getPage()) + "." + F->getName()).str());
  }
};

} // namespace

std::unique_ptr<TargetCodeGenInfo>
CodeGen::createR88TargetCodeGenInfo(CodeGenModule &CGM) {
  return std::make_unique<R88TargetCodeGenInfo>(CGM.getTypes());
}
