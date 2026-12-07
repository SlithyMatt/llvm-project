add_llvm_component_library(LLVMR88Info
  R88TargetInfo.cpp

  LINK_COMPONENTS
  MC
  Support

  ADD_TO_COMPONENT
  R88
  )
