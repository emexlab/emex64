add_lldb_library(lldbPluginABIEmex64 PLUGIN
  ABISysV_emex64.cpp

  LINK_COMPONENTS
    Support
    TargetParser
  LINK_LIBS
    lldbCore
    lldbSymbol
    lldbTarget
    lldbValueObject
  )
