add_library(unigram_gguf SHARED "${UNIGRAM_GGUF_ADAPTER_DIR}/unigram_gguf.cpp"
    "${UNIGRAM_GGUF_ADAPTER_DIR}/unigram_gguf_dispatch.cpp")
set_source_files_properties("${UNIGRAM_GGUF_ADAPTER_DIR}/unigram_gguf.cpp" PROPERTIES COMPILE_DEFINITIONS
    "UNIGRAM_GGUF_STATIC;unigram_gguf_create=unigram_gguf_baseline_create;unigram_gguf_free=unigram_gguf_baseline_free;unigram_gguf_run=unigram_gguf_baseline_run")
if (UNIGRAM_GGUF_RUNTIME_DISPATCH)
    target_compile_definitions(unigram_gguf PRIVATE UNIGRAM_GGUF_RUNTIME_DISPATCH
        UNIGRAM_GGUF_AVX2_LIBRARY="${CMAKE_SHARED_LIBRARY_PREFIX}unigram_gguf_avx2${CMAKE_SHARED_LIBRARY_SUFFIX}")
endif()
if (NOT UNIGRAM_GGUF_CPU_PROFILE)
    set(UNIGRAM_GGUF_CPU_PROFILE portable)
endif()
target_compile_definitions(unigram_gguf PRIVATE UNIGRAM_GGUF_CPU_PROFILE="${UNIGRAM_GGUF_CPU_PROFILE}")
if (UNIGRAM_GGUF_OUTPUT_NAME)
    set_target_properties(unigram_gguf PROPERTIES OUTPUT_NAME "${UNIGRAM_GGUF_OUTPUT_NAME}")
endif()
set_target_properties(unigram_gguf PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_compile_features(unigram_gguf PRIVATE cxx_std_17)
target_compile_definitions(unigram_gguf PRIVATE UNIGRAM_GGUF_BUILD)
target_include_directories(unigram_gguf PRIVATE
    "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/ggml/include"
    "${UNIGRAM_GGUF_ADAPTER_DIR}/../runtime")
target_link_libraries(unigram_gguf PRIVATE transcribe ${CMAKE_DL_LIBS})
set_target_properties(unigram_gguf PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
if (APPLE)
    set_target_properties(unigram_gguf PROPERTIES
        MACOSX_RPATH ON INSTALL_NAME_DIR "@rpath" BUILD_WITH_INSTALL_NAME_DIR TRUE)
    target_link_options(unigram_gguf PRIVATE
        "-Wl,-exported_symbols_list,${UNIGRAM_GGUF_ADAPTER_DIR}/exports.apple")
elseif (NOT WIN32)
    target_link_options(unigram_gguf PRIVATE
        "-Wl,--exclude-libs,ALL"
        "-Wl,--version-script=${UNIGRAM_GGUF_ADAPTER_DIR}/exports.map")
endif()
if (ANDROID)
    target_link_options(unigram_gguf PRIVATE
        "-Wl,-z,max-page-size=16384" "-Wl,-z,common-page-size=16384")
endif()
