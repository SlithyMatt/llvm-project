//===-- R88AsmParser.cpp - Parse Rocket88 assembly ------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The instruction syntax of gas and r88asm (r88-backends docs/DESIGN.md
// section 5): lda #$12, lda #lo(sym), sta $1234, jmpr label, lda (bc),
// inc bc. As in gas, #imm8 instructions whose operand is 0 take their Zero
// form, and sym & $FF and sym >> 8 mean lo(sym) and hi(sym).
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/R88MCAsmInfo.h"
#include "MCTargetDesc/R88MCTargetDesc.h"
#include "TargetInfo/R88TargetInfo.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCParser/AsmLexer.h"
#include "llvm/MC/MCParser/MCParsedAsmOperand.h"
#include "llvm/MC/MCParser/MCTargetAsmParser.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/Compiler.h"

using namespace llvm;

namespace {

class R88Operand : public MCParsedAsmOperand {
public:
  enum KindTy { Token, Reg, Imm, Addr } Kind;

private:
  StringRef Tok;
  MCRegister RegNo;
  const MCExpr *Expr = nullptr;
  SMLoc Start, End;

public:
  R88Operand(KindTy K, SMLoc S, SMLoc E) : Kind(K), Start(S), End(E) {}

  static std::unique_ptr<R88Operand> createToken(StringRef T, SMLoc S) {
    auto Op = std::make_unique<R88Operand>(Token, S, S);
    Op->Tok = T;
    return Op;
  }
  static std::unique_ptr<R88Operand> createReg(MCRegister R, SMLoc S,
                                               SMLoc E) {
    auto Op = std::make_unique<R88Operand>(Reg, S, E);
    Op->RegNo = R;
    return Op;
  }
  static std::unique_ptr<R88Operand> createExpr(KindTy K, const MCExpr *E,
                                                SMLoc S, SMLoc End) {
    auto Op = std::make_unique<R88Operand>(K, S, End);
    Op->Expr = E;
    return Op;
  }

  bool isToken() const override { return Kind == Token; }
  bool isImm() const override { return Kind == Imm || Kind == Addr; }
  bool isReg() const override { return Kind == Reg; }
  bool isMem() const override { return false; }
  MCRegister getReg() const override { return RegNo; }
  StringRef getToken() const { return Tok; }
  const MCExpr *getExpr() const { return Expr; }
  SMLoc getStartLoc() const override { return Start; }
  SMLoc getEndLoc() const override { return End; }

  // The classes of R88InstrInfo.td
  bool isImm8() const { return Kind == Imm; }
  bool isAddr16() const { return Kind == Addr; }
  bool isBrTarget8() const { return Kind == Addr; }

  void addRegOperands(MCInst &Inst, unsigned N) const {
    Inst.addOperand(MCOperand::createReg(RegNo));
  }
  void addExprOperands(MCInst &Inst, unsigned N) const {
    Inst.addOperand(MCOperand::createExpr(Expr));
  }

  void print(raw_ostream &OS, const MCAsmInfo &MAI) const override {
    if (Kind == Token) {
      OS << "Token: " << Tok;
      return;
    }
    if (Kind == Reg) {
      OS << "Reg: " << RegNo.id();
      return;
    }
    OS << (Kind == Imm ? "Imm: " : "Addr: ");
    MAI.printExpr(OS, *Expr);
  }
};

class R88AsmParser : public MCTargetAsmParser {
  MCAsmParser &Parser;

#define GET_ASSEMBLER_HEADER
#include "R88GenAsmMatcher.inc"

  bool parseOperand(OperandVector &Operands);
  const MCExpr *rewriteLoHi(const MCExpr *E);

public:
  R88AsmParser(const MCSubtargetInfo &STI, MCAsmParser &Parser,
               const MCInstrInfo &MII)
      : MCTargetAsmParser(STI, MII), Parser(Parser) {
    MCAsmParserExtension::Initialize(Parser);
    setAvailableFeatures(ComputeAvailableFeatures(STI.getFeatureBits()));
  }

  bool parseRegister(MCRegister &Reg, SMLoc &StartLoc, SMLoc &EndLoc) override {
    return Error(StartLoc, "the Rocket88 has no register operands here");
  }
  ParseStatus tryParseRegister(MCRegister &Reg, SMLoc &StartLoc,
                               SMLoc &EndLoc) override {
    return ParseStatus::NoMatch;
  }

  bool parseInstruction(ParseInstructionInfo &Info, StringRef Name,
                        SMLoc NameLoc, OperandVector &Operands) override;
  bool matchAndEmitInstruction(SMLoc IDLoc, unsigned &Opcode,
                               OperandVector &Operands, MCStreamer &Out,
                               uint64_t &ErrorInfo,
                               bool MatchingInlineAsm) override;
  bool parsePrimaryExpr(const MCExpr *&Res, SMLoc &EndLoc) override;
  bool parseDataExpr(const MCExpr *&Res) override {
    if (Parser.parseExpression(Res))
      return true;
    Res = rewriteLoHi(Res);
    return false;
  }
};
} // namespace

#define GET_REGISTER_MATCHER
#define GET_MATCHER_IMPLEMENTATION
#include "R88GenAsmMatcher.inc"

// lo(x), hi(x), page(x), lo(page(x)), hi(page(x))
bool R88AsmParser::parsePrimaryExpr(const MCExpr *&Res, SMLoc &EndLoc) {
  AsmLexer &Lexer = getLexer();
  if (Lexer.is(AsmToken::Identifier) && Lexer.peekTok().is(AsmToken::LParen)) {
    uint16_t S = StringSwitch<uint16_t>(Lexer.getTok().getIdentifier())
                     .Case("lo", R88::S_LO)
                     .Case("hi", R88::S_HI)
                     .Case("page", R88::S_PAGE)
                     .Default(R88::S_None);
    if (S != R88::S_None) {
      SMLoc Loc = Lexer.getLoc();
      Lex(); // lo
      Lex(); // (
      const MCExpr *Inner;
      if (Parser.parseExpression(Inner, EndLoc))
        return true;
      if (Lexer.isNot(AsmToken::RParen))
        return Error(Lexer.getLoc(), "expected ')'");
      EndLoc = Lexer.getTok().getEndLoc();
      Lex(); // )
      if (const auto *SE = dyn_cast<MCSpecifierExpr>(Inner)) {
        if (SE->getSpecifier() != R88::S_PAGE || S == R88::S_PAGE)
          return Error(Loc, "only lo(page(x)) and hi(page(x)) can nest");
        S = S == R88::S_LO ? R88::S_PAGE_LO : R88::S_PAGE_HI;
        Inner = SE->getSubExpr();
      }
      Res = MCSpecifierExpr::create(Inner, S, getContext(), Loc);
      return false;
    }
  }
  return Parser.parsePrimaryExpr(Res, EndLoc, nullptr);
}

// sym & $FF is lo(sym), and sym >> 8 and (sym >> 8) & $FF are hi(sym), when
// sym isn't a constant, as r88asm code writes them (gas does the same)
const MCExpr *R88AsmParser::rewriteLoHi(const MCExpr *E) {
  const auto *BE = dyn_cast<MCBinaryExpr>(E);
  if (!BE)
    return E;
  const auto *RHS = dyn_cast<MCConstantExpr>(BE->getRHS());
  if (!RHS)
    return E;
  int64_t V;
  auto isShr8 = [&](const MCExpr *X, const MCExpr *&Of) {
    const auto *B = dyn_cast<MCBinaryExpr>(X);
    const auto *C = B ? dyn_cast<MCConstantExpr>(B->getRHS()) : nullptr;
    if (!C || C->getValue() != 8 ||
        (B->getOpcode() != MCBinaryExpr::AShr &&
         B->getOpcode() != MCBinaryExpr::LShr))
      return false;
    Of = B->getLHS();
    return true;
  };
  const MCExpr *Of;
  if (BE->getOpcode() == MCBinaryExpr::And && RHS->getValue() == 0xff) {
    if (isShr8(BE->getLHS(), Of) && !Of->evaluateAsAbsolute(V))
      return MCSpecifierExpr::create(Of, R88::S_HI, getContext());
    if (!BE->getLHS()->evaluateAsAbsolute(V))
      return MCSpecifierExpr::create(BE->getLHS(), R88::S_LO, getContext());
  }
  if (isShr8(BE, Of) && !Of->evaluateAsAbsolute(V))
    return MCSpecifierExpr::create(Of, R88::S_HI, getContext());
  return E;
}

bool R88AsmParser::parseOperand(OperandVector &Operands) {
  AsmLexer &Lexer = getLexer();
  SMLoc S = Lexer.getLoc(), E;

  // #imm8
  if (Lexer.is(AsmToken::Hash)) {
    Lex();
    const MCExpr *Expr;
    if (Parser.parseExpression(Expr, E))
      return true;
    Operands.push_back(
        R88Operand::createExpr(R88Operand::Imm, rewriteLoHi(Expr), S, E));
    return false;
  }

  // (bc) and (dd)
  if (Lexer.is(AsmToken::LParen)) {
    AsmToken Toks[2];
    if (Lexer.peekTokens(Toks) == 2 && Toks[0].is(AsmToken::Identifier) &&
        Toks[1].is(AsmToken::RParen)) {
      StringRef R = Toks[0].getIdentifier();
      if (R.equals_insensitive("bc") || R.equals_insensitive("dd")) {
        Lex();
        Lex();
        Lex();
        Operands.push_back(R88Operand::createToken(
            R.equals_insensitive("bc") ? "(bc)" : "(dd)", S));
        return false;
      }
    }
  }

  // a, b, c, p, bc, dd, ee: alone, since a label can have one of these names
  // only where an address can't be
  if (Lexer.is(AsmToken::Identifier) &&
      Lexer.peekTok().is(AsmToken::EndOfStatement)) {
    MCRegister R = StringSwitch<MCRegister>(Lexer.getTok().getIdentifier().lower())
                       .Case("a", R88::A)
                       .Case("b", R88::B)
                       .Case("c", R88::C)
                       .Case("p", R88::P)
                       .Case("bc", R88::BC)
                       .Case("dd", R88::DD)
                       .Case("ee", R88::EE)
                       .Default(MCRegister());
    if (R) {
      E = Lexer.getTok().getEndLoc();
      Lex();
      Operands.push_back(R88Operand::createReg(R, S, E));
      return false;
    }
  }

  // An address or a branch target
  const MCExpr *Expr;
  if (Parser.parseExpression(Expr, E))
    return true;
  Operands.push_back(
      R88Operand::createExpr(R88Operand::Addr, rewriteLoHi(Expr), S, E));
  return false;
}

bool R88AsmParser::parseInstruction(ParseInstructionInfo &Info,
                                    StringRef Name, SMLoc NameLoc,
                                    OperandVector &Operands) {
  // Mnemonics are case-insensitive, as in r88asm
  Operands.push_back(R88Operand::createToken(
      StringRef(getContext().allocateString(Name.lower())), NameLoc));
  if (getLexer().is(AsmToken::EndOfStatement)) {
    Lex();
    return false;
  }
  if (parseOperand(Operands))
    return true;
  if (getLexer().isNot(AsmToken::EndOfStatement))
    return Error(getLexer().getLoc(), "unexpected token after the operand");
  Lex();
  return false;
}

bool R88AsmParser::matchAndEmitInstruction(SMLoc IDLoc, unsigned &Opcode,
                                           OperandVector &Operands,
                                           MCStreamer &Out,
                                           uint64_t &ErrorInfo,
                                           bool MatchingInlineAsm) {
  MCInst Inst;
  switch (MatchInstructionImpl(Operands, Inst, ErrorInfo, MatchingInlineAsm)) {
  case Match_Success:
    break;
  case Match_MnemonicFail:
    return Error(IDLoc, "unknown instruction");
  case Match_MissingFeature:
    return Error(IDLoc, "instruction needs an ISA extension");
  case Match_InvalidOperand: {
    SMLoc Loc = IDLoc;
    if (ErrorInfo != ~0ULL && ErrorInfo < Operands.size())
      Loc = Operands[ErrorInfo]->getStartLoc();
    return Error(Loc, "'" +
                          static_cast<R88Operand &>(*Operands[0]).getToken() +
                          "' can't take that operand");
  }
  default:
    return Error(IDLoc, "invalid instruction");
  }

  // The Zero form, when the operand is 0, as gas chooses it; when the
  // operand isn't known yet, relaxation decides (R88AsmBackend)
  if (const R88::ZeroForm *Z = R88::getZeroForm(Inst.getOpcode());
      Z && Z->Imm == Inst.getOpcode()) {
    int64_t V;
    const MCExpr *E = Inst.getOperand(0).getExpr();
    if (E->evaluateAsAbsolute(V)) {
      if (V < -128 || V > 255)
        return Error(Operands[1]->getStartLoc(),
                     "value doesn't fit in a byte");
      if (V == 0) {
        Inst.clear();
        Inst.setOpcode(Z->Zero);
      }
    } else {
      Inst.setOpcode(Z->Relax);
    }
  } else if (Inst.getNumOperands() == 1 && Inst.getOperand(0).isExpr()) {
    int64_t V;
    const MCInstrDesc &Desc = MII.get(Inst.getOpcode());
    if (Desc.getSize() == 3 &&
        Inst.getOperand(0).getExpr()->evaluateAsAbsolute(V) &&
        (V < -32768 || V > 65535))
      return Error(Operands[1]->getStartLoc(),
                   "value doesn't fit in 16 bits");
  }
  Inst.setLoc(IDLoc);
  Out.emitInstruction(Inst, getSTI());
  Opcode = Inst.getOpcode();
  return false;
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void LLVMInitializeR88AsmParser() {
  RegisterMCAsmParser<R88AsmParser> X(getTheR88Target());
}
