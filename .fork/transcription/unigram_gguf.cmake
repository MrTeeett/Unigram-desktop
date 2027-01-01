include(ExternalProject)
set(unigram_gguf_root "${CMAKE_CURRENT_LIST_DIR}")
if (CMAKE_SIZEOF_VOID_P LESS 8)
    add_library(unigram_gguf STATIC "${unigram_gguf_root}/gguf/unigram_gguf_unavailable.cpp")
    target_compile_features(unigram_gguf PRIVATE cxx_std_17)
    target_compile_definitions(unigram_gguf PUBLIC UNIGRAM_GGUF_STATIC)
    target_include_directories(unigram_gguf PUBLIC "${unigram_gguf_root}/gguf")
    return()
endif()
set(unigram_gguf_binary "${CMAKE_CURRENT_BINARY_DIR}/unigram-gguf-runtime")
get_property(unigram_gguf_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if (unigram_gguf_multi_config)
    set(unigram_gguf_config "$<CONFIG>")
    set(unigram_gguf_configs ${CMAKE_CONFIGURATION_TYPES})
else()
    set(unigram_gguf_config "${CMAKE_BUILD_TYPE}")
    if (NOT unigram_gguf_config)
        set(unigram_gguf_config Debug)
    endif()
    set(unigram_gguf_configs "${unigram_gguf_config}")
endif()
string(REPLACE ";" "," unigram_gguf_configuration_types "${unigram_gguf_configs}")
set(unigram_gguf_args
    "-DCMAKE_BUILD_TYPE=${unigram_gguf_config}"
    "-DCMAKE_CONFIGURATION_TYPES=${unigram_gguf_configuration_types}"
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON
    -DTRANSCRIBE_BUILD_SHARED=OFF
    -DTRANSCRIBE_BUILD_TESTS=OFF
    -DTRANSCRIBE_BUILD_EXAMPLES=OFF
    -DTRANSCRIBE_BUILD_TOOLS=OFF
    -DTRANSCRIBE_INSTALL=OFF
    -DTRANSCRIBE_METAL=OFF
    -DTRANSCRIBE_VULKAN=OFF
    -DTRANSCRIBE_CUDA=OFF
    -DTRANSCRIBE_HIP=OFF
    -DTRANSCRIBE_USE_SYSTEM_BLAS=OFF
    -DTRANSCRIBE_USE_OPENMP=OFF
    -DTRANSCRIBE_X86_CONSERVATIVE=ON
    -DGGML_NATIVE=OFF
    -DGGML_OPENMP=OFF
    -DGGML_CCACHE=OFF
    -DGGML_CPU_KLEIDIAI=OFF
    "-DUNIGRAM_GGUF_ADAPTER_DIR=${unigram_gguf_root}/gguf")
if (MSVC)
    if (DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
        list(APPEND unigram_gguf_args "-DCMAKE_MSVC_RUNTIME_LIBRARY=${CMAKE_MSVC_RUNTIME_LIBRARY}")
    endif()
    list(APPEND unigram_gguf_args "-DCMAKE_C_FLAGS_DEBUG=/Zi /O2 /Ob2"
        "-DCMAKE_CXX_FLAGS_DEBUG=/Zi /O2 /Ob2")
else()
    list(APPEND unigram_gguf_args "-DCMAKE_C_FLAGS_DEBUG=-g -O3"
        "-DCMAKE_CXX_FLAGS_DEBUG=-g -O3")
endif()
set(unigram_gguf_runtime_dispatch OFF)
set(unigram_gguf_target_processor "${CMAKE_SYSTEM_PROCESSOR}")
if (MSVC AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID)
    set(unigram_gguf_target_processor "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
elseif (APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(unigram_gguf_target_processor "${CMAKE_OSX_ARCHITECTURES}")
endif()
if (UNIGRAM_WHISPER_CPU_PROFILE STREQUAL "auto" AND NOT ANDROID
    AND unigram_gguf_target_processor MATCHES "^(x86_64|amd64|AMD64|x64|X64|i[3-6]86|x86)$")
    set(unigram_gguf_runtime_dispatch ON)
endif()
list(APPEND unigram_gguf_args "-DUNIGRAM_GGUF_RUNTIME_DISPATCH=${unigram_gguf_runtime_dispatch}")
set(unigram_gguf_avx2 OFF)
if (UNIGRAM_WHISPER_CPU_PROFILE STREQUAL "avx2")
    set(unigram_gguf_avx2 ON)
endif()
if (unigram_gguf_avx2)
    list(APPEND unigram_gguf_args -DUNIGRAM_GGUF_CPU_PROFILE=avx2)
else()
    list(APPEND unigram_gguf_args -DUNIGRAM_GGUF_CPU_PROFILE=portable)
endif()
foreach(unigram_flag IN ITEMS SSE42 BMI2 AVX AVX2 FMA F16C)
    list(APPEND unigram_gguf_args "-DGGML_${unigram_flag}=${unigram_gguf_avx2}")
endforeach()
if (ANDROID)
    list(APPEND unigram_gguf_args
        "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        "-DANDROID_ABI=${ANDROID_ABI}"
        "-DANDROID_PLATFORM=${ANDROID_PLATFORM}"
        -DANDROID_STL=c++_static)
    if (ANDROID_ABI STREQUAL "arm64-v8a")
        list(APPEND unigram_gguf_args -DGGML_CPU_ARM_ARCH=armv8-a)
    endif()
endif()
if (APPLE)
    string(REPLACE ";" "," unigram_gguf_osx_archs "${CMAKE_OSX_ARCHITECTURES}")
    list(APPEND unigram_gguf_args "-DCMAKE_OSX_ARCHITECTURES=${unigram_gguf_osx_archs}"
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
endif()
set(unigram_gguf_library "${unigram_gguf_binary}/${unigram_gguf_config}/${CMAKE_SHARED_LIBRARY_PREFIX}unigram_gguf${CMAKE_SHARED_LIBRARY_SUFFIX}")
set(unigram_gguf_byproducts "${unigram_gguf_library}")
if (WIN32)
    set(unigram_gguf_implib "${unigram_gguf_binary}/${unigram_gguf_config}/unigram_gguf.lib")
    list(APPEND unigram_gguf_byproducts "${unigram_gguf_implib}")
endif()
ExternalProject_Add(unigram_gguf_build
    SOURCE_DIR "${unigram_gguf_root}/transcribe.cpp"
    BINARY_DIR "${unigram_gguf_binary}"
    ${unigram_arm_generator}
    LIST_SEPARATOR ,
    CMAKE_ARGS ${unigram_gguf_args} ${unigram_arm_compilers}
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config ${unigram_gguf_config} --target unigram_gguf --parallel 1
    INSTALL_COMMAND ""
    BUILD_ALWAYS TRUE
    BUILD_BYPRODUCTS ${unigram_gguf_byproducts})
add_library(unigram_gguf SHARED IMPORTED GLOBAL)
set_target_properties(unigram_gguf PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${unigram_gguf_root}/gguf")
foreach(unigram_config IN LISTS unigram_gguf_configs)
    string(TOUPPER "${unigram_config}" unigram_config_upper)
    set_property(TARGET unigram_gguf APPEND PROPERTY IMPORTED_CONFIGURATIONS "${unigram_config}")
    set_target_properties(unigram_gguf PROPERTIES
        IMPORTED_LOCATION_${unigram_config_upper} "${unigram_gguf_binary}/${unigram_config}/${CMAKE_SHARED_LIBRARY_PREFIX}unigram_gguf${CMAKE_SHARED_LIBRARY_SUFFIX}")
    if (WIN32)
        set_target_properties(unigram_gguf PROPERTIES
            IMPORTED_IMPLIB_${unigram_config_upper} "${unigram_gguf_binary}/${unigram_config}/unigram_gguf.lib")
    endif()
endforeach()
add_dependencies(unigram_gguf unigram_gguf_build)
set(unigram_gguf_runtime_files "${unigram_gguf_library}")
if (unigram_gguf_runtime_dispatch)
    set(unigram_gguf_avx2_args ${unigram_gguf_args})
    list(FILTER unigram_gguf_avx2_args EXCLUDE REGEX "^-D(GGML_(SSE42|BMI2|AVX|AVX2|FMA|F16C)|UNIGRAM_GGUF_RUNTIME_DISPATCH|UNIGRAM_GGUF_CPU_PROFILE)=")
    foreach(unigram_flag IN ITEMS SSE42 BMI2 AVX AVX2 FMA F16C)
        list(APPEND unigram_gguf_avx2_args "-DGGML_${unigram_flag}=ON")
    endforeach()
    list(APPEND unigram_gguf_avx2_args -DUNIGRAM_GGUF_RUNTIME_DISPATCH=OFF
        -DUNIGRAM_GGUF_CPU_PROFILE=avx2 -DUNIGRAM_GGUF_OUTPUT_NAME=unigram_gguf_avx2)
    set(unigram_gguf_avx2_library "${unigram_gguf_binary}-avx2/${unigram_gguf_config}/${CMAKE_SHARED_LIBRARY_PREFIX}unigram_gguf_avx2${CMAKE_SHARED_LIBRARY_SUFFIX}")
    ExternalProject_Add(unigram_gguf_avx2_build
        SOURCE_DIR "${unigram_gguf_root}/transcribe.cpp"
        BINARY_DIR "${unigram_gguf_binary}-avx2"
        LIST_SEPARATOR ,
        CMAKE_ARGS ${unigram_gguf_avx2_args}
        BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config ${unigram_gguf_config} --target unigram_gguf --parallel 1
        INSTALL_COMMAND "" BUILD_ALWAYS TRUE BUILD_BYPRODUCTS "${unigram_gguf_avx2_library}")
    add_dependencies(unigram_gguf_avx2_build unigram_gguf_build)
    list(APPEND unigram_gguf_runtime_files "${unigram_gguf_avx2_library}")
endif()
if (TARGET Telegram)
    if (APPLE)
        target_link_options(Telegram PRIVATE "-Wl,-rpath,@executable_path")
    elseif (UNIX)
        set_property(TARGET Telegram APPEND PROPERTY BUILD_RPATH "$ORIGIN")
        set_property(TARGET Telegram APPEND PROPERTY INSTALL_RPATH "$ORIGIN")
    endif()
    if (LINUX AND DESKTOP_APP_USE_PACKAGED)
        include(GNUInstallDirs)
        install(FILES ${unigram_gguf_runtime_files} DESTINATION "${CMAKE_INSTALL_BINDIR}")
    endif()
    add_custom_target(unigram_gguf_runtime_copy
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Telegram>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${unigram_gguf_runtime_files} "$<TARGET_FILE_DIR:Telegram>"
        VERBATIM)
    add_dependencies(unigram_gguf_runtime_copy unigram_gguf_build)
    if (unigram_gguf_runtime_dispatch)
        add_dependencies(unigram_gguf_runtime_copy unigram_gguf_avx2_build)
    endif()
    add_dependencies(Telegram unigram_gguf_runtime_copy)
endif()
