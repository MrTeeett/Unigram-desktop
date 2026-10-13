function(nx_add_whisper)
    # Distribution builds stay portable. A local build directory may choose a
    # different default; an explicit cache value always takes precedence.
    set(nx_whisper_default_cpu_profile "portable")
    include("${CMAKE_BINARY_DIR}/nx-whisper.local.cmake" OPTIONAL)
    set(NX_WHISPER_CPU_PROFILE "${nx_whisper_default_cpu_profile}" CACHE STRING
        "Whisper CPU profile: portable, or avx2 (requires AVX2/FMA/F16C/BMI2)")
    set_property(CACHE NX_WHISPER_CPU_PROFILE PROPERTY STRINGS portable avx2)
    if (NOT NX_WHISPER_CPU_PROFILE MATCHES "^(portable|avx2)$")
        message(FATAL_ERROR "NX_WHISPER_CPU_PROFILE must be portable or avx2")
    endif()
    if (NX_WHISPER_CPU_PROFILE STREQUAL "avx2")
        if (NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64|x64|X64|i[3-6]86|x86)$")
            message(FATAL_ERROR "The Whisper avx2 profile requires an x86 target")
        endif()
        if (APPLE AND CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
            message(FATAL_ERROR "Use the portable Whisper profile for ARM or universal macOS builds")
        endif()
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
    if (NX_WHISPER_CPU_PROFILE STREQUAL "avx2")
        foreach(option IN ITEMS GGML_SSE42 GGML_BMI2 GGML_AVX GGML_AVX2 GGML_FMA GGML_F16C)
            set(${option} ON)
        endforeach()
    endif()
    message(STATUS "NX Whisper CPU profile: ${NX_WHISPER_CPU_PROFILE}")
    set(NX_WHISPER_VULKAN "AUTO" CACHE STRING "Whisper Vulkan backend: AUTO, ON or OFF")
    set_property(CACHE NX_WHISPER_VULKAN PROPERTY STRINGS AUTO ON OFF)
    if (NOT NX_WHISPER_VULKAN MATCHES "^(AUTO|ON|OFF)$")
        message(FATAL_ERROR "NX_WHISPER_VULKAN must be AUTO, ON or OFF")
    endif()
    if (NOT NX_WHISPER_VULKAN STREQUAL "OFF")
        if (DEFINED ENV{VULKAN_SDK})
            list(APPEND CMAKE_PREFIX_PATH "$ENV{VULKAN_SDK}")
        endif()
        find_path(Vulkan_INCLUDE_DIR NAMES vulkan/vulkan.hpp
            HINTS "$ENV{VULKAN_SDK}/include" "$ENV{VULKAN_SDK}/Include" NO_CMAKE_FIND_ROOT_PATH)
        find_program(Vulkan_GLSLC_EXECUTABLE NAMES glslc
            HINTS "$ENV{VULKAN_SDK}/bin" "$ENV{VULKAN_SDK}/Bin" NO_CMAKE_FIND_ROOT_PATH)
        find_package(SPIRV-Headers CONFIG QUIET NO_CMAKE_FIND_ROOT_PATH)
        if (Vulkan_INCLUDE_DIR AND Vulkan_GLSLC_EXECUTABLE AND SPIRV-Headers_FOUND)
            set(GGML_VULKAN ON)
        elseif (NX_WHISPER_VULKAN STREQUAL "ON")
            message(FATAL_ERROR "Whisper Vulkan needs host Vulkan-Hpp headers, glslc and SPIRV-Headers")
        else()
            message(STATUS "NX Whisper: Vulkan unavailable; install host Vulkan-Hpp, glslc and SPIRV-Headers to enable GPU")
        endif()
    endif()
    message(STATUS "NX Whisper Vulkan backend: ${GGML_VULKAN}")
    set(GGML_CPU ON)
    add_subdirectory(${src_loc}/../ThirdParty/whisper.cpp ${CMAKE_CURRENT_BINARY_DIR}/nx-whisper EXCLUDE_FROM_ALL)
endfunction()
nx_add_whisper()
target_link_libraries(Telegram PRIVATE whisper)
