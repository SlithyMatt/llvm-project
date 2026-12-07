add_llvm_component_library(LLVMR88Disassembler
  R88Disassembler.cpp

  LINK_COMPONENTS
  MCDisassembler
  MC
  R88Desc
  R88Info
  Support

  ADD_TO_COMPONENT
  R88
  )
