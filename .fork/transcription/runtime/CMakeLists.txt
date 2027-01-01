cmake_minimum_required(VERSION 3.22)
project(unigram_whisper_avx2_runtime LANGUAGES C CXX)

set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION OFF)
foreach(language IN ITEMS C CXX)
    if (MSVC)
        set(CMAKE_${language}_FLAGS_DEBUG "/Zi /O2 /Ob2")
    else()
        set(CMAKE_${language}_FLAGS_DEBUG "-g -O3")
    endif()
endforeach()
set(CMAKE_MSVC_RUNTIME_CHECKS "")
foreach(option IN ITEMS WHISPER_BUILD_IS_DEV WHISPER_BUILD_TESTS WHISPER_BUILD_EXAMPLES
    WHISPER_BUILD_SERVER WHISPER_CURL WHISPER_COREML WHISPER_OPENVINO
    WHISPER_ALL_WARNINGS WHISPER_ALL_WARNINGS_3RD_PARTY
    GGML_BUILD_TESTS GGML_BUILD_EXAMPLES GGML_OPENMP GGML_NATIVE GGML_LTO
    GGML_BACKEND_DL GGML_RPC GGML_CPU_KLEIDIAI GGML_ACCELERATE GGML_BLAS
    GGML_CUDA GGML_OPENCL GGML_METAL GGML_CPU_ALL_VARIANTS GGML_AVX_VNNI
    GGML_AVX512 GGML_AVX512_VBMI GGML_AVX512_VNNI GGML_AVX512_BF16
    GGML_AMX_TILE GGML_AMX_INT8 GGML_AMX_BF16)
    set(${option} OFF)
endforeach()
if (UNIGRAM_WHISPER_ARM64)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
    add_subdirectory("${UNIGRAM_WHISPER_SOURCE}" whisper EXCLUDE_FROM_ALL)
    return()
endif()
foreach(option IN ITEMS GGML_CPU GGML_SSE42 GGML_BMI2 GGML_AVX GGML_AVX2 GGML_FMA GGML_F16C)
    set(${option} ON)
endforeach()
add_subdirectory("${UNIGRAM_WHISPER_SOURCE}" whisper EXCLUDE_FROM_ALL)
add_library(unigram_whisper_avx2 SHARED whisper_module.cpp)
target_compile_features(unigram_whisper_avx2 PRIVATE cxx_std_17)
target_link_libraries(unigram_whisper_avx2 PRIVATE whisper)
set_target_properties(unigram_whisper_avx2 PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
if (APPLE)
    target_link_options(unigram_whisper_avx2 PRIVATE "-Wl,-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/whisper.exports.apple")
    set_target_properties(unigram_whisper_avx2 PROPERTIES MACOSX_RPATH ON INSTALL_NAME_DIR "@rpath" BUILD_WITH_INSTALL_NAME_DIR TRUE)
elseif (NOT WIN32)
    target_link_options(unigram_whisper_avx2 PRIVATE "-Wl,--exclude-libs,ALL"
        "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/whisper.exports.map")
endif()
