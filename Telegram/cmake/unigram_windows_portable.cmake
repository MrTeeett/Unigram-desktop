if (WIN32)
    find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
    add_custom_target(unigram_windows_portable
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/.fork/tests/check_windows_runtime.py"
            "$<TARGET_FILE_DIR:Telegram>"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/.fork/tools/windows_portable.py"
            --source "$<TARGET_FILE_DIR:Telegram>"
            --output "${CMAKE_BINARY_DIR}/Unigram-$<CONFIG>-portable.zip"
        DEPENDS Telegram
        VERBATIM)
endif()
