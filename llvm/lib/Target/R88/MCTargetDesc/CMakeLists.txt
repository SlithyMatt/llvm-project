add_llvm_component_library(LLVMR88Desc
  R88AsmBackend.cpp
  R88ELFObjectWriter.cpp
  R88InstPrinter.cpp
  R88MCAsmInfo.cpp
  R88MCCodeEmitter.cpp
  R88MCTargetDesc.cpp

  LINK_COMPONENTS
  MC
  R88Info
  Support
  TargetParser

  ADD_TO_COMPONENT
  R88
  )
