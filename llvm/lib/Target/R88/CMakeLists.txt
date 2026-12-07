add_llvm_component_group(R88)

set(LLVM_TARGET_DEFINITIONS R88.td)

tablegen(LLVM R88GenAsmMatcher.inc -gen-asm-matcher)
tablegen(LLVM R88GenAsmWriter.inc -gen-asm-writer)
tablegen(LLVM R88GenDisassemblerTables.inc -gen-disassembler)
tablegen(LLVM R88GenInstrInfo.inc -gen-instr-info)
tablegen(LLVM R88GenMCCodeEmitter.inc -gen-emitter)
tablegen(LLVM R88GenRegisterBank.inc -gen-register-bank)
tablegen(LLVM R88GenRegisterInfo.inc -gen-register-info)
tablegen(LLVM R88GenSubtargetInfo.inc -gen-subtarget)

add_public_tablegen_target(R88CommonTableGen)

add_llvm_target(R88CodeGen
  GISel/R88CallLowering.cpp
  GISel/R88InstructionSelector.cpp
  GISel/R88LegalizerInfo.cpp
  GISel/R88RegisterBankInfo.cpp
  R88AsmPrinter.cpp
  R88FrameLowering.cpp
  R88ISelLowering.cpp
  R88LowerFar.cpp
  R88InstrInfo.cpp
  R88RegisterInfo.cpp
  R88Subtarget.cpp
  R88TargetMachine.cpp

  LINK_COMPONENTS
  Analysis
  AsmPrinter
  CodeGen
  CodeGenTypes
  Core
  GlobalISel
  MC
  R88Desc
  R88Info
  Support
  Target
  TargetParser

  ADD_TO_COMPONENT
  R88
  )

add_subdirectory(MCTargetDesc)
add_subdirectory(TargetInfo)
add_subdirectory(AsmParser)
add_subdirectory(Disassembler)
