# A separate program for what needs a second process: being killed, holding a board, a portable copy.
add_executable(storage_helper helper.cpp StorageTest.h)
target_link_libraries(storage_helper PRIVATE wb_all wb_testkit)
wb_options(storage_helper)

foreach(t file session library damage move portable speed)
  wb_add_test(storage_test_${t} SOURCES test_${t}.cpp StorageTest.h LABELS storage)
  add_dependencies(storage_test_${t} storage_helper)
endforeach()
foreach(part 1 2)   # 25 random moments each
  wb_add_test(storage_test_kill_${part} SOURCES test_kill.cpp StorageTest.h LABELS storage)
  target_compile_definitions(storage_test_kill_${part} PRIVATE WB_PART=${part})
  add_dependencies(storage_test_kill_${part} storage_helper)
endforeach()
