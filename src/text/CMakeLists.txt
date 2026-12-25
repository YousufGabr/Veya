wb_add_module(text SOURCES TextModel.cpp TextModel.h TextEditing.cpp TextEditing.h TextTools.cpp LIBS Qt6::Quick Qt6::GuiPrivate)
qt_add_resources(wb_text wb_text_qml PREFIX /wb/text BASE ${CMAKE_SOURCE_DIR}/qml-modules/text
                 FILES ${CMAKE_SOURCE_DIR}/qml-modules/text/TextEditorOverlay.qml)
