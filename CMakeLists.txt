cmake_minimum_required(VERSION 3.16)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_compile_options("$<$<AND:$<C_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:C>>:/utf-8>")
    add_compile_options("$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/utf-8>")
    add_compile_options("$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/Zc:__cplusplus>")
    project(dummy)
endif()

set(TPSTUB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../tp_stub CACHE PATH "Path to tp_stub directory")
include(${TPSTUB_DIR}/krkrz.cmake)

find_package(PNG REQUIRED)
find_package(WebP CONFIG REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)
find_path(PICOJSON_INCLUDE_DIR "picojson/picojson.h" REQUIRED)

# 描画は本体の 2D メッシュ描画口 (TVPGpuDrawMesh2D) だけを使うので、
# GPU モードの本体と OpenGL ES 版の本体で同じ DLL を使える
krkrz_plugin(krkrlivliv
    NCBIND
    SOURCES
        src/LivLivPlayer.cpp
        src/Package.cpp
        src/GpuSink.cpp
        src/LicensesGen.cpp
        src/core/Common.cpp
        src/core/Params.cpp
        src/core/Model.cpp
        src/core/Dynamics.cpp
        src/core/Parts.cpp
        src/core/Puppet.cpp
        src/core/PuppetDraw.cpp
        src/core/Motion.cpp
        src/core/MotionTables.cpp
        src/core/Character.cpp
        src/core/Mark.cpp
        src/core/Zip.cpp
    INCLUDES
        ${PICOJSON_INCLUDE_DIR}
    LIBRARIES
        PNG::PNG
        WebP::webpdecoder
        ZLIB::ZLIB
        Threads::Threads
)
target_compile_features(krkrlivliv PRIVATE cxx_std_17)
