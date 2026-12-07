cmake_minimum_required(VERSION 3.15)
project(dfuastc LANGUAGES CXX)

foreach(opt
        ASTCENC_CLI
        ASTCENC_ISA_NATIVE
        ASTCENC_ISA_NONE
        ASTCENC_ISA_AVX2
        ASTCENC_ISA_SSE41
        ASTCENC_ISA_SSE2
        ASTCENC_ISA_SVE_128
        ASTCENC_ISA_SVE_256
        ASTCENC_SHAREDLIB
        ASTCENC_UNITTEST
        ASTCENC_WERROR)
    set(${opt} OFF CACHE BOOL "" FORCE)
endforeach()
set(ASTCENC_ISA_NEON ON CACHE BOOL "" FORCE)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../astcenc/src" astcenc)
set_target_properties(astcenc-neon-static PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(dfuastc SHARED dfu_astc_plugin.cpp)
target_compile_features(dfuastc PRIVATE cxx_std_14)
target_include_directories(dfuastc PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../astcenc/src/Source")
target_link_libraries(dfuastc PRIVATE astcenc-neon-static)
target_compile_options(dfuastc PRIVATE -O2 -pthread)
target_link_options(dfuastc PRIVATE
    -pthread
    -static-libstdc++
    -static-libgcc
    -Wl,-soname,libdfuastc.so
    -Wl,-z,relro,-z,now,-z,noexecstack)
set_target_properties(dfuastc PROPERTIES
    OUTPUT_NAME dfuastc
    PREFIX "lib"
    SUFFIX ".so")
