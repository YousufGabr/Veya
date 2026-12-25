foreach(t smoothing outline erase speed samples)
  wb_add_test(ink_${t} SOURCES test_${t}.cpp LABELS ink)
endforeach()
target_compile_definitions(ink_samples PRIVATE SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/samples")
set_tests_properties(ink_speed PROPERTIES RUN_SERIAL TRUE)
foreach(s 1 2 3 4)                        # 4 x 25,000 random erases
  wb_add_test(ink_random_erase_${s} SOURCES random_erase.cpp LABELS ink)
  target_compile_definitions(ink_random_erase_${s} PRIVATE SEED=${s})
endforeach()
