wb_add_module(content
  SOURCES Reading.cpp Reading.h PdfReader.cpp PdfReader.h PictureCache.cpp PictureCache.h StoreUse.h
          EmojiSet.cpp EmojiSet.h EmojiTool.cpp EmojiTool.h ContentSource.cpp ContentSource.h
          ContentImport.cpp ContentImport.h ContentBackend.cpp ContentBackend.h Install.cpp
  LIBS Qt6::Svg Qt6::Concurrent Qt6::Quick)

# The emojis, in several parts so that they compile side by side.
file(GLOB emoji RELATIVE ${CMAKE_SOURCE_DIR}/assets/emoji ${CMAKE_SOURCE_DIR}/assets/emoji/*.svg)
list(LENGTH emoji count)
set(part 0)
while(count GREATER 0)
  list(SUBLIST emoji 0 400 files)
  list(TRANSFORM files PREPEND ${CMAKE_SOURCE_DIR}/assets/emoji/)
  qt_add_resources(wb_content wb_emoji_${part} PREFIX /wb/emoji BASE ${CMAKE_SOURCE_DIR}/assets/emoji FILES ${files})
  if(count GREATER 400)
    list(SUBLIST emoji 400 -1 emoji)
  else()
    set(emoji "")
  endif()
  list(LENGTH emoji count)
  math(EXPR part "${part} + 1")
endwhile()
qt_add_resources(wb_content wb_emoji_index PREFIX /wb/emoji BASE ${CMAKE_SOURCE_DIR}/assets/emoji
  FILES ${CMAKE_SOURCE_DIR}/assets/emoji/index.json)

# Compiled ahead, so that they open at once. Their addresses are qrc:/wb/content/<name>.
set(qml_files)
foreach(f EmojiPicker.qml PdfImportDialog.qml)
  set(path ${CMAKE_SOURCE_DIR}/qml-modules/content/${f})
  set_source_files_properties(${path} PROPERTIES QT_RESOURCE_ALIAS ${f})
  list(APPEND qml_files ${path})
endforeach()
qt_add_qml_module(wb_content URI wb.content VERSION 1.0 NO_PLUGIN NO_LINT RESOURCE_PREFIX /
  OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/wb/content QML_FILES ${qml_files})
