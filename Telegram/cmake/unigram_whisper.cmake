if (POLICY CMP0225)
    cmake_policy(SET CMP0225 NEW)
endif()
set(unigram_arm_generator "")
set(unigram_arm_compilers "")
if (build_winarm AND MSVC)
    # Both GGML copies need clang-cl for portable ARM64 kernels.
    include(ExternalProject)
    find_program(unigram_clang_cl clang-cl HINTS "$ENV{ProgramFiles}/LLVM/bin" REQUIRED)
    set(unigram_arm_generator CMAKE_GENERATOR "Ninja Multi-Config")
    set(unigram_arm_compilers
        "-DCMAKE_C_COMPILER=${unigram_clang_cl}" "-DCMAKE_CXX_COMPILER=${unigram_clang_cl}"
        -DCMAKE_C_COMPILER_TARGET=aarch64-pc-windows-msvc
        -DCMAKE_CXX_COMPILER_TARGET=aarch64-pc-windows-msvc
        -DCMAKE_MSVC_RUNTIME_CHECKS=)
endif()

function(unigram_add_whisper)
    # Auto builds portable code plus an isolated AVX2 runtime for x86 targets.
    # An explicit cache value can still request a single fixed profile.
    set(unigram_whisper_default_cpu_profile "auto")
    include("${CMAKE_BINARY_DIR}/unigram-whisper.local.cmake" OPTIONAL)
    set(UNIGRAM_WHISPER_CPU_PROFILE "${unigram_whisper_default_cpu_profile}" CACHE STRING
        "Whisper CPU profile: auto (runtime selection), portable, or avx2")
    set_property(CACHE UNIGRAM_WHISPER_CPU_PROFILE PROPERTY STRINGS auto portable avx2)
    if (NOT UNIGRAM_WHISPER_CPU_PROFILE MATCHES "^(auto|portable|avx2)$")
        message(FATAL_ERROR "UNIGRAM_WHISPER_CPU_PROFILE must be auto, portable or avx2")
    endif()
    if (UNIGRAM_WHISPER_CPU_PROFILE STREQUAL "avx2")
        if (NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64|x64|X64|i[3-6]86|x86)$")
            message(FATAL_ERROR "The Whisper avx2 profile requires an x86 target")
        endif()
        if (APPLE AND CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
            message(FATAL_ERROR "Use the portable Whisper profile for ARM or universal macOS builds")
        endif()
    endif()
    if (unigram_arm_generator)
        set(source "${src_loc}/../ThirdParty/whisper.cpp")
        set(binary "${CMAKE_CURRENT_BINARY_DIR}/unigram-whisper-arm64")
        set(libraries "")
        foreach(name IN ITEMS whisper ggml ggml-cpu ggml-base)
            list(APPEND libraries "${binary}/lib/$<CONFIG>/${name}.lib")
        endforeach()
        ExternalProject_Add(unigram_whisper_arm64
            SOURCE_DIR "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../.fork/transcription/runtime"
            BINARY_DIR "${binary}"
            ${unigram_arm_generator}
            CMAKE_ARGS ${unigram_arm_compilers} -DUNIGRAM_WHISPER_ARM64=ON -DGGML_CCACHE=OFF
                "-DUNIGRAM_WHISPER_SOURCE=${source}"
                "-DCMAKE_MSVC_RUNTIME_LIBRARY=${CMAKE_MSVC_RUNTIME_LIBRARY}"
            BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config $<CONFIG> --target whisper --parallel 1
            INSTALL_COMMAND "" BUILD_ALWAYS TRUE BUILD_BYPRODUCTS ${libraries})
        add_library(whisper INTERFACE)
        add_dependencies(whisper unigram_whisper_arm64)
        target_include_directories(whisper INTERFACE "${source}/include" "${source}/ggml/include")
        target_link_libraries(whisper INTERFACE ${libraries})
        return()
    endif()
    # Whisper declares CMake 3.5; use a supported policy floor on CMake 4.
    if (NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM OR CMAKE_POLICY_VERSION_MINIMUM VERSION_LESS 3.10)
        set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
    endif()
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(BUILD_SHARED_LIBS OFF)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    # Unoptimized inference kernels are too slow even for short messages.
    # Keep Debug symbols/ABI; these flags apply only to the imported runtime.
    foreach(language IN ITEMS C CXX)
        if (MSVC)
            # /RTC and /Od conflict with optimization; /Ob0 disables inlining.
            string(REGEX REPLACE "[/-]RTC(su|[1csu])" "" CMAKE_${language}_FLAGS_DEBUG "${CMAKE_${language}_FLAGS_DEBUG}")
            string(REGEX REPLACE "[/-]O(d|b0)" "" CMAKE_${language}_FLAGS_DEBUG "${CMAKE_${language}_FLAGS_DEBUG}")
            string(APPEND CMAKE_${language}_FLAGS_DEBUG " /O2 /Ob2")
        else()
            string(APPEND CMAKE_${language}_FLAGS_DEBUG " -O3")
        endif()
    endforeach()
    if (MSVC)
        set(CMAKE_MSVC_RUNTIME_CHECKS "")
        # GGML enables ASM even though its MSVC CPU build has no assembly sources.
        set(CMAKE_POLICY_DEFAULT_CMP0194 OLD)
    endif()
    foreach(option IN ITEMS
        WHISPER_BUILD_IS_DEV WHISPER_BUILD_TESTS WHISPER_BUILD_EXAMPLES
        WHISPER_BUILD_SERVER WHISPER_CURL WHISPER_COREML WHISPER_OPENVINO
        WHISPER_ALL_WARNINGS WHISPER_ALL_WARNINGS_3RD_PARTY
        GGML_BUILD_TESTS GGML_BUILD_EXAMPLES GGML_OPENMP GGML_NATIVE GGML_LTO
        GGML_BACKEND_DL GGML_RPC GGML_CPU_KLEIDIAI GGML_ACCELERATE GGML_BLAS
        GGML_CUDA GGML_VULKAN GGML_OPENCL GGML_METAL
        GGML_CPU_ALL_VARIANTS GGML_SSE42 GGML_BMI2
        GGML_AVX GGML_AVX2 GGML_FMA GGML_F16C GGML_AVX_VNNI
        GGML_AVX512 GGML_AVX512_VBMI GGML_AVX512_VNNI GGML_AVX512_BF16
        GGML_AMX_TILE GGML_AMX_INT8 GGML_AMX_BF16)
        set(${option} OFF)
    endforeach()
    if (UNIGRAM_WHISPER_CPU_PROFILE STREQUAL "avx2")
        foreach(option IN ITEMS GGML_SSE42 GGML_BMI2 GGML_AVX GGML_AVX2 GGML_FMA GGML_F16C)
            set(${option} ON)
        endforeach()
    endif()
    message(STATUS "Unigram Whisper CPU profile: ${UNIGRAM_WHISPER_CPU_PROFILE}")
    message(STATUS "Unigram Whisper: CPU only")
    set(GGML_CPU ON)
    # A portable CPU build can leave both lists empty under --warn-uninitialized.
    set(ARCH_FLAGS "")
    set(ARCH_DEFINITIONS "")
    unigram_add_dependency(${src_loc}/../ThirdParty/whisper.cpp ${CMAKE_CURRENT_BINARY_DIR}/unigram-whisper EXCLUDE_FROM_ALL)
    if (APPLE)
        foreach(target IN ITEMS whisper ggml ggml-base ggml-cpu)
            target_compile_options(${target} PRIVATE -Wno-error=shorten-64-to-32)
        endforeach()
    endif()
endfunction()
unigram_add_whisper()
target_link_libraries(Telegram PRIVATE whisper)
include(${CMAKE_CURRENT_LIST_DIR}/../../.fork/transcription/unigram_gguf.cmake)
target_link_libraries(Telegram PRIVATE unigram_gguf)
if (WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    if (MSVC)
        get_target_property(unigram_windows_link_options common_options INTERFACE_LINK_OPTIONS)
        list(TRANSFORM unigram_windows_link_options REPLACE
            "^/DEPENDENTLOADFLAG:0x800$"
            "/DEPENDENTLOADFLAG:$<IF:$<STREQUAL:$<TARGET_PROPERTY:NAME>,Telegram>,0xA00,0x800>")
        set_property(TARGET common_options PROPERTY INTERFACE_LINK_OPTIONS "${unigram_windows_link_options}")
    endif()
endif()
if (unigram_gguf_runtime_dispatch)
    include(${CMAKE_CURRENT_LIST_DIR}/../../.fork/transcription/runtime/whisper_avx2.cmake)
    target_compile_definitions(Telegram PRIVATE UNIGRAM_WHISPER_RUNTIME_DISPATCH
        UNIGRAM_WHISPER_AVX2_LIBRARY="${CMAKE_SHARED_LIBRARY_PREFIX}unigram_whisper_avx2${CMAKE_SHARED_LIBRARY_SUFFIX}")
endif()
target_include_directories(Telegram PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../.fork/transcription/runtime)
target_link_libraries(Telegram PRIVATE ${CMAKE_DL_LIBS})
if (UNIGRAM_WHISPER_CPU_PROFILE STREQUAL "avx2")
    target_compile_definitions(Telegram PRIVATE UNIGRAM_WHISPER_FIXED_AVX2)
endif()
