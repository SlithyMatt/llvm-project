add_llvm_component_library(LLVMR88AsmParser
  R88AsmParser.cpp

  LINK_COMPONENTS
  MC
  MCParser
  R88Desc
  R88Info
  Support
  TargetParser

  ADD_TO_COMPONENT
  R88
  )
