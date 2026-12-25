# Tests that every implementation of a module has to pass, stand-in or real.
# WB_REAL_<MODULE> is defined when the module is the real one.
foreach(m IN LISTS WB_MODULES)
  file(GLOB files CONFIGURE_DEPENDS ${m}/test_*.cpp)
  foreach(f IN LISTS files)
    get_filename_component(n ${f} NAME_WE)
    wb_add_test(contract_${m}_${n} SOURCES ${f} LABELS "contract;${m}")
    foreach(r IN LISTS _wb_real)
      string(TOUPPER ${r} R)
      target_compile_definitions(contract_${m}_${n} PRIVATE WB_REAL_${R})
    endforeach()
  endforeach()
endforeach()
