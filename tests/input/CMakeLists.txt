foreach(n routing modes draw touch_wheel speed)
  wb_add_test(input_test_${n} SOURCES test_${n}.cpp Recorder.h LABELS input)
endforeach()
# Needs the real screen: Windows only delivers its synthetic pen to a visible window.
wb_add_test(input_test_windows_pen SOURCES test_windows_pen.cpp Recorder.h LIBS user32 LABELS input SCREEN)
