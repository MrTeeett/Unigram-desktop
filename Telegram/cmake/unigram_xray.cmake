find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(UNIGRAM_XRAY_LIBRARY "" CACHE FILEPATH "Pre-provisioned libXray v26.10.10 shared library")
if ((APPLE OR (WIN32 AND CMAKE_SIZEOF_VOID_P LESS 8)) AND NOT UNIGRAM_XRAY_LIBRARY)
    return()
endif()
target_compile_definitions(Telegram PRIVATE UNIGRAM_XRAY_SUPPORTED=1)
if (WIN32)
    set(_unigram_xray_os windows)
    set(_unigram_xray_extension dll)
elseif (APPLE)
    if (NOT UNIGRAM_XRAY_LIBRARY)
        message(FATAL_ERROR "Provision the libXray v26.10.10 macOS cgo library and set UNIGRAM_XRAY_LIBRARY")
    endif()
    set(_unigram_xray_extension dylib)
else()
    set(_unigram_xray_os linux)
    set(_unigram_xray_extension so)
endif()

if (build_winarm OR CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
    set(_unigram_xray_arch arm64)
else()
    set(_unigram_xray_arch x64)
endif()

if (NOT UNIGRAM_XRAY_LIBRARY)
    set(_unigram_xray_binary "${CMAKE_BINARY_DIR}/unigram-xray/libXray.${_unigram_xray_extension}")
    add_custom_command(OUTPUT "${_unigram_xray_binary}"
        COMMAND ${Python3_EXECUTABLE}
            "${CMAKE_SOURCE_DIR}/.fork/tools/fetch_xray.py"
            "${_unigram_xray_os}-${_unigram_xray_arch}" "${_unigram_xray_binary}"
        DEPENDS "${CMAKE_SOURCE_DIR}/.fork/tools/fetch_xray.py"
        VERBATIM
    )
    add_custom_target(unigram_xray_runtime DEPENDS "${_unigram_xray_binary}")
    add_dependencies(Telegram unigram_xray_runtime)
else()
    if (NOT EXISTS "${UNIGRAM_XRAY_LIBRARY}")
        message(FATAL_ERROR "UNIGRAM_XRAY_LIBRARY does not exist")
    endif()
    set(_unigram_xray_binary "${UNIGRAM_XRAY_LIBRARY}")
endif()

if (APPLE)
    set(_unigram_xray_destination "$<TARGET_FILE_DIR:Telegram>/../Frameworks")
else()
    set(_unigram_xray_destination "$<TARGET_FILE_DIR:Telegram>/unigram-xray")
endif()
add_custom_command(TARGET Telegram POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_unigram_xray_destination}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_unigram_xray_binary}"
        "${_unigram_xray_destination}/libXray.${_unigram_xray_extension}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/.fork/licenses/libxray-MIT.txt"
        "${CMAKE_SOURCE_DIR}/.fork/licenses/xray-core-MPL-2.0.txt"
        "${CMAKE_SOURCE_DIR}/.fork/licenses/xray-NOTICE.txt"
        "${_unigram_xray_destination}"
    VERBATIM
)

include(${CMAKE_CURRENT_LIST_DIR}/unigram_xray_webview.cmake)
