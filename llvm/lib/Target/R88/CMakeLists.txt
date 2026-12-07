add_llvm_component_group(R88)

set(LLVM_TARGET_DEFINITIONS R88.td)

tablegen(LLVM R88GenAsmMatcher.inc -gen-asm-matcher)
tablegen(LLVM R88GenAsmWriter.inc -gen-asm-writer)
tablegen(LLVM R88GenDisassemblerTables.inc -gen-disassembler)
tablegen(LLVM R88GenInstrInfo.inc -gen-instr-info)
tablegen(LLVM R88GenMCCodeEmitter.inc -gen-emitter)
tablegen(LLVM R88GenRegisterInfo.inc -gen-register-info)
tablegen(LLVM R88GenSubtargetInfo.inc -gen-subtarget)

add_public_tablegen_target(R88CommonTableGen)

# Code generation is milestone M3b: until then, only the MC layer.
add_llvm_target(R88CodeGen
  R88TargetMachine.cpp

  LINK_COMPONENTS
  MC
  R88Desc
  R88Info
  Support
  Target

  ADD_TO_COMPONENT
  R88
  )

add_subdirectory(MCTargetDesc)
add_subdirectory(TargetInfo)
add_subdirectory(AsmParser)
add_subdirectory(Disassembler)
