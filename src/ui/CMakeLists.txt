wb_add_module(ui SOURCES
  AppController.cpp AppController.h BoardController.cpp BoardController.h BoardsModel.cpp BoardsModel.h
  CloudController.cpp CloudController.h ExportController.cpp ExportController.h GroupsModel.cpp GroupsModel.h
  Images.cpp Images.h Install.cpp KeyMap.cpp KeyMap.h PenList.cpp PenList.h PresetList.h
  FlowLine.cpp FlowLine.h
  SettingsController.cpp SettingsController.h SharedBoardsModel.cpp SharedBoardsModel.h
  UpdateController.cpp UpdateController.h
  WindowEvents.cpp WindowEvents.h
  LIBS Qt6::Quick Qt6::Svg Qt6::Network dwmapi)

# The QML files are compiled ahead of time: faster start, and nothing is written to a cache folder.
set(root ${CMAKE_SOURCE_DIR})
file(GLOB qml CONFIGURE_DEPENDS ${root}/qml/*.qml ${root}/qml/*/*.qml)
foreach(f IN LISTS qml)
  file(RELATIVE_PATH alias ${root}/qml ${f})
  set_source_files_properties(${f} PROPERTIES QT_RESOURCE_ALIAS ${alias})
endforeach()
set_source_files_properties(${root}/qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(wb_ui URI wb.ui VERSION 1.0 RESOURCE_PREFIX /   # gives qrc:/wb/ui/
                  NO_PLUGIN NO_LINT NO_GENERATE_QMLTYPES OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml_ui QML_FILES ${qml})

file(GLOB icons CONFIGURE_DEPENDS ${root}/assets/icons/*.svg)
qt_add_resources(wb_ui wb_ui_icons PREFIX /wb/ui/icons BASE ${root}/assets/icons FILES ${icons})
file(GLOB brand CONFIGURE_DEPENDS ${root}/assets/brand/*)
qt_add_resources(wb_ui wb_ui_brand PREFIX /wb/ui/brand BASE ${root}/assets/brand FILES ${brand})
qt_add_shaders(wb_ui wb_ui_shaders BATCHABLE PREFIX /wb/ui/shaders BASE ${root}/qml/shaders
               FILES ${root}/qml/shaders/reveal.frag ${root}/qml/shaders/wipe.frag ${root}/qml/shaders/pen.frag
                     ${root}/qml/shaders/under.frag ${root}/qml/shaders/aurora.frag)
file(GLOB notices CONFIGURE_DEPENDS ${root}/third_party/notices/*.txt)
qt_add_resources(wb_ui wb_ui_notices PREFIX /wb/ui/notices BASE ${root}/third_party/notices FILES ${notices})
qt_add_resources(wb_ui wb_ui_licence PREFIX /wb/ui BASE ${root} FILES ${root}/LICENSE)
