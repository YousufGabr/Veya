wb_add_module(render SOURCES CanvasItem.cpp CanvasItem.h Live.cpp Live.h Mesh.cpp Mesh.h Nodes.cpp Nodes.h Pictures.cpp Pictures.h
                             Scene.cpp Scene.h Thumbnail.cpp Thumbnail.h
                     LIBS Qt6::Quick Qt6::GuiPrivate earcut)
set_source_files_properties(shaders/common.glsl shaders/line.glsl shaders/cover.glsl PROPERTIES HEADER_FILE_ONLY ON)
qt_add_shaders(wb_render wb_render_shaders BATCHABLE PREFIX /wb/render
               FILES shaders/ink.vert shaders/ink.frag shaders/pencil.vert shaders/pencil.frag
                     shaders/picture.vert shaders/picture.frag shaders/paper.vert shaders/paper.frag)
