foreach(n flow problems shortcuts idle access settings cloud_ui)
  wb_add_test(ui_${n} SOURCES test_${n}.cpp UiTest.h LABELS ui)
endforeach()
# Every screen, at 100 % and 150 % scaling. The pictures go to tests/ui/screens.
wb_add_test(ui_screens SOURCES test_screens.cpp UiTest.h LABELS ui)
target_compile_definitions(ui_screens PRIVATE SCREENS="${CMAKE_CURRENT_SOURCE_DIR}/screens")
set_tests_properties(ui_screens PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1")
add_test(NAME ui_screens_150 COMMAND ui_screens)
set_tests_properties(ui_screens_150 PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1.5" TIMEOUT 300 LABELS ui)
# The same once more in the dark theme
add_test(NAME ui_screens_dark COMMAND ui_screens)
set_tests_properties(ui_screens_dark PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1.5;WB_DARK=1" TIMEOUT 300 LABELS ui)
# There is one Windows clipboard and one keyboard focus: one interface test at a time.
foreach(n flow problems shortcuts idle access settings cloud_ui screens screens_150 screens_dark)
  set_tests_properties(ui_${n} PROPERTIES RESOURCE_LOCK desktop)
endforeach()
