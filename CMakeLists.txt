#-------------------------------------------------------------------------------------------------
#  llimgshrink - side by side image converter          Dennis Lang  https://landenlabs.com
#  Copyright (c) 2026 Dennis Lang
#
#  Windows: build.bat       (downloads Qt and the image libraries into deps\ the first time)
#  Mac:     see README.md
#-------------------------------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.21)
project(llimgshrink VERSION 1.0.0 LANGUAGES C CXX)

option(SINGLE_FILE "Link Qt and the C runtime into the program (build.bat single)" OFF)
if(SINGLE_FILE)
  set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8 /MP /Zc:__cplusplus)
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Concurrent Test)
if(SINGLE_FILE)
  find_package(Qt6 REQUIRED COMPONENTS Svg)       # its plugins are linked in, not found at run time
endif()
find_package(ZLIB REQUIRED)
find_package(PNG REQUIRED)
find_package(GIF REQUIRED)
find_package(JPEG REQUIRED)                 # mozjpeg, from ports/mozjpeg
find_package(OpenCV CONFIG REQUIRED COMPONENTS core imgproc)

add_library(smallfry STATIC third_party/smallfry/metric.c)
target_include_directories(smallfry PUBLIC third_party/smallfry)
if(MSVC)
  target_compile_options(smallfry PRIVATE /W0)
endif()

add_library(core STATIC
  src/core/Codec.cpp      src/core/Codec.h
  src/core/Compare.cpp    src/core/Compare.h
  src/core/Pipeline.cpp   src/core/Pipeline.h
  src/core/Quantizer.cpp  src/core/Quantizer.h
)
target_include_directories(core PUBLIC src)
target_include_directories(core SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
target_link_libraries(core PUBLIC Qt6::Gui PRIVATE smallfry JPEG::JPEG PNG::PNG GIF::GIF ${OpenCV_LIBS})

# Version from the VERSION file, date of this build
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS VERSION)
file(STRINGS VERSION APP_VERSION LIMIT_COUNT 1)
string(REGEX REPLACE "^v?" "v" APP_VERSION "${APP_VERSION}")     # set-version writes it without the v
string(TIMESTAMP BUILD_DATE "%Y-%m-%d")

add_library(ui STATIC
  src/ui/AboutDialog.cpp   src/ui/AboutDialog.h
  src/ui/ConvertPanel.cpp  src/ui/ConvertPanel.h
  src/ui/FolderPanel.cpp   src/ui/FolderPanel.h
  src/ui/ImageView.cpp     src/ui/ImageView.h
  src/ui/MainWindow.cpp    src/ui/MainWindow.h
  src/ui/StatsPanel.cpp    src/ui/StatsPanel.h
)
target_link_libraries(ui PUBLIC core Qt6::Widgets Qt6::Concurrent)
set_source_files_properties(src/ui/AboutDialog.cpp PROPERTIES COMPILE_DEFINITIONS
  "APP_VERSION=\"${APP_VERSION}\";BUILD_DATE=\"${BUILD_DATE}\"")
qt_add_resources(ui images PREFIX / FILES screens/landenlabs.webp)

qt_add_executable(llimgshrink WIN32 MACOSX_BUNDLE src/main.cpp)
target_compile_definitions(llimgshrink PRIVATE APP_VERSION="${APP_VERSION}")
target_link_libraries(llimgshrink PRIVATE ui)

enable_testing()
foreach(name test_core test_ui)
  qt_add_executable(${name} tests/${name}.cpp)
  target_link_libraries(${name} PRIVATE ui Qt6::Test)
  add_test(NAME ${name} COMMAND ${name})
endforeach()
