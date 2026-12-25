wb_add_module(ui SOURCES FakeUi.cpp FakeUi.h LIBS Qt6::Quick)
qt_add_resources(wb_ui wb_fake_ui PREFIX /wb/ui BASE ${CMAKE_CURRENT_SOURCE_DIR} FILES Main.qml)
