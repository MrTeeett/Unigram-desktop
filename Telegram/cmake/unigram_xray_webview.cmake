if (NOT WIN32 OR NOT TARGET lib_webview)
    return()
endif()

find_package(Git REQUIRED)
set(_unigram_webview_source "${CMAKE_SOURCE_DIR}/Telegram/lib_webview")
set(_unigram_webview_overlay "${CMAKE_BINARY_DIR}/unigram-xray-webview")
set(_unigram_webview_files
    webview/webview_interface.h
    webview/webview_embed.h
    webview/webview_embed.cpp
    webview/platform/win/webview_win.cpp
    webview/platform/win/webview_windows_edge_chromium.cpp
)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/.fork/tools/prepare_xray_webview.py"
    "${CMAKE_SOURCE_DIR}/.fork/patches/xray-webview-proxy.patch"
)
foreach (_unigram_webview_file IN LISTS _unigram_webview_files)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_unigram_webview_source}/${_unigram_webview_file}")
endforeach()
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/.fork/tools/prepare_xray_webview.py"
        --source "${_unigram_webview_source}" --output "${_unigram_webview_overlay}" --git "${GIT_EXECUTABLE}"
    RESULT_VARIABLE _unigram_webview_result
    OUTPUT_VARIABLE _unigram_webview_stdout
    ERROR_VARIABLE _unigram_webview_stderr
)
if (NOT _unigram_webview_result EQUAL 0)
    message(FATAL_ERROR "Could not prepare the pinned Xray WebView2 overlay: ${_unigram_webview_stderr}")
endif()
get_target_property(_unigram_webview_sources lib_webview SOURCES)
foreach (_unigram_webview_file IN LISTS _unigram_webview_files)
    list(FIND _unigram_webview_sources "${_unigram_webview_source}/${_unigram_webview_file}" _unigram_webview_index)
    if (_unigram_webview_index EQUAL -1)
        message(FATAL_ERROR "Missing pinned WebView2 source: ${_unigram_webview_file}")
    endif()
    list(REMOVE_AT _unigram_webview_sources ${_unigram_webview_index})
    list(INSERT _unigram_webview_sources ${_unigram_webview_index} "${_unigram_webview_overlay}/${_unigram_webview_file}")
endforeach()
set_property(TARGET lib_webview PROPERTY SOURCES "${_unigram_webview_sources}")
target_include_directories(lib_webview BEFORE PUBLIC "${_unigram_webview_overlay}")
