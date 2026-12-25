wb_add_test(spike_pdf SOURCES spike_pdf.cpp LIBS pdfium)
wb_add_test(spike_tablet SOURCES spike_tablet.cpp)
wb_add_test(spike_blend SOURCES spike_blend.cpp LIBS Qt6::QuickPrivate)
qt_add_shaders(spike_blend spike_shaders BATCHABLE PREFIX /spike FILES spike.vert spike.frag)
