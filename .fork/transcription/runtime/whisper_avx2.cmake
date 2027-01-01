set(unigram_whisper_binary "${CMAKE_CURRENT_BINARY_DIR}/unigram-whisper-runtime-avx2")
set(unigram_whisper_runtime_file "${unigram_whisper_binary}/${unigram_gguf_config}/${CMAKE_SHARED_LIBRARY_PREFIX}unigram_whisper_avx2${CMAKE_SHARED_LIBRARY_SUFFIX}")
set(unigram_whisper_runtime_args
    "-DUNIGRAM_WHISPER_SOURCE=${src_loc}/../ThirdParty/whisper.cpp"
    "-DCMAKE_BUILD_TYPE=${unigram_gguf_config}"
    "-DCMAKE_CONFIGURATION_TYPES=${unigram_gguf_configuration_types}"
    "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
    "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
    "-DGGML_VULKAN=$<BOOL:$<TARGET_EXISTS:ggml-vulkan>>")
# The Linux image uses CC="ccache gcc" and CXX="ccache g++".
foreach(unigram_variable IN ITEMS CMAKE_C_COMPILER_ARG1 CMAKE_CXX_COMPILER_ARG1
    Vulkan_INCLUDE_DIR Vulkan_GLSLC_EXECUTABLE SPIRV-Headers_DIR
    CMAKE_OSX_ARCHITECTURES CMAKE_OSX_DEPLOYMENT_TARGET CMAKE_OSX_SYSROOT
    CMAKE_MSVC_RUNTIME_LIBRARY)
    if (DEFINED ${unigram_variable})
        list(APPEND unigram_whisper_runtime_args "-D${unigram_variable}=${${unigram_variable}}")
    endif()
endforeach()
ExternalProject_Add(unigram_whisper_avx2_build
    SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}"
    BINARY_DIR "${unigram_whisper_binary}"
    LIST_SEPARATOR ,
    CMAKE_ARGS ${unigram_whisper_runtime_args}
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config ${unigram_gguf_config} --target unigram_whisper_avx2 --parallel 1
    INSTALL_COMMAND "" BUILD_ALWAYS TRUE BUILD_BYPRODUCTS "${unigram_whisper_runtime_file}")
add_dependencies(unigram_whisper_avx2_build unigram_gguf_avx2_build)
add_custom_target(unigram_whisper_runtime_copy
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Telegram>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${unigram_whisper_runtime_file}" "$<TARGET_FILE_DIR:Telegram>"
    VERBATIM)
add_dependencies(unigram_whisper_runtime_copy unigram_whisper_avx2_build)
add_dependencies(Telegram unigram_whisper_runtime_copy)
if (LINUX AND DESKTOP_APP_USE_PACKAGED)
    install(FILES "${unigram_whisper_runtime_file}" DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
