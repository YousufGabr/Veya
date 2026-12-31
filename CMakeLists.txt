cmake_minimum_required(VERSION 3.29)
project(Whiteboard LANGUAGES CXX)
if(NOT MSVC)
  message(FATAL_ERROR "Build with MSVC, through tools/dev.cmd. Found: ${CMAKE_CXX_COMPILER}")
endif()
list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
include(Branding)
include(WbModule)
option(WB_TESTS "Build the tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui GuiPrivate Qml Quick QuickPrivate QuickControls2 Sql Svg
             Concurrent Network ShaderTools Test)
qt_policy(SET QTP0001 NEW)
configure_file(cmake/Branding.h.in ${CMAKE_BINARY_DIR}/generated/Branding.h @ONLY)
configure_file(cmake/branding.iss.in ${CMAKE_BINARY_DIR}/generated/branding.iss @ONLY)

# ---- third party
add_library(pdfium SHARED IMPORTED GLOBAL)
set_target_properties(pdfium PROPERTIES
  IMPORTED_LOCATION ${CMAKE_SOURCE_DIR}/third_party/pdfium/bin/pdfium.dll
  IMPORTED_IMPLIB ${CMAKE_SOURCE_DIR}/third_party/pdfium/lib/pdfium.dll.lib
  INTERFACE_INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR}/third_party/pdfium/include)
file(GLOB clipper_src ${CMAKE_SOURCE_DIR}/third_party/clipper2/CPP/Clipper2Lib/src/*.cpp)
add_library(clipper2 STATIC ${clipper_src})
target_include_directories(clipper2 SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/clipper2/CPP/Clipper2Lib/include)
set_target_properties(clipper2 PROPERTIES AUTOMOC OFF)
add_library(earcut INTERFACE)
target_include_directories(earcut SYSTEM INTERFACE ${CMAKE_SOURCE_DIR}/third_party/earcut/include)

# ---- own code
file(GLOB contract_headers CONFIGURE_DEPENDS src/contracts/*.h src/contracts/grain.glsl)
file(GLOB core_src CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h)
add_library(wb_core STATIC ${contract_headers} ${core_src})
target_include_directories(wb_core PUBLIC src/contracts src/core ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(wb_core PUBLIC Qt6::Core Qt6::Gui Qt6::Concurrent pdfium)
target_precompile_headers(wb_core PRIVATE <QtCore> <QtGui> <algorithm> <cmath> <functional> <memory> <optional> <variant> <vector>)
wb_options(wb_core)

foreach(m IN LISTS WB_MODULES)
  if(m IN_LIST _wb_real)
    add_subdirectory(src/${m} src_${m})
  else()
    add_subdirectory(src/fakes/${m} fake_${m})
  endif()
  list(APPEND module_libs wb_${m})
endforeach()
message(STATUS "Real modules: ${_wb_real}")

add_library(wb_all STATIC src/app/InstallAll.cpp)
target_link_libraries(wb_all PUBLIC ${module_libs} wb_core Qt6::Quick Qt6::QuickControls2)
wb_options(wb_all)

qt_add_executable(Whiteboard WIN32 src/app/main.cpp)
if(EXISTS ${WB_ICON})
  string(REPLACE "." "," WB_VERSION_COMMAS "${WB_APP_VERSION}.0")
  configure_file(cmake/app.rc.in ${CMAKE_BINARY_DIR}/generated/app.rc @ONLY)
  enable_language(RC)
  target_sources(Whiteboard PRIVATE ${CMAKE_BINARY_DIR}/generated/app.rc)
endif()
target_link_libraries(Whiteboard PRIVATE wb_all Qt6::Quick)
wb_options(Whiteboard)
set_target_properties(Whiteboard PROPERTIES OUTPUT_NAME ${WB_APP_NAME})

if(WB_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# Run by hand after changing the icon: make_icon assets/branding/app.svg assets/branding/app.ico
add_executable(make_icon EXCLUDE_FROM_ALL tools/make_icon/main.cpp)
target_link_libraries(make_icon PRIVATE Qt6::Gui Qt6::Svg)
