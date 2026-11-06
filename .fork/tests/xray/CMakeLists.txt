cmake_minimum_required(VERSION 3.25)
project(unigram_xray_config_tests LANGUAGES C CXX)
find_package(Qt6 REQUIRED COMPONENTS Core Gui)
get_filename_component(UNIGRAM_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
add_executable(unigram_xray_config_tests
    config_test.cpp
    "${UNIGRAM_SOURCE}/Telegram/SourceFiles/unigram/proxy/xray_config.cpp"
)
target_compile_features(unigram_xray_config_tests PRIVATE cxx_std_23)
target_include_directories(unigram_xray_config_tests PRIVATE
    "${UNIGRAM_SOURCE}/Telegram/SourceFiles"
    "${UNIGRAM_SOURCE}/Telegram/lib_base"
    "${UNIGRAM_SOURCE}/Telegram/ThirdParty/GSL/include"
)
target_precompile_headers(unigram_xray_config_tests PRIVATE
    "${UNIGRAM_SOURCE}/Telegram/lib_base/base/basic_types.h")
target_link_libraries(unigram_xray_config_tests PRIVATE Qt6::Core)
if(MSVC)
    target_compile_options(unigram_xray_config_tests PRIVATE /utf-8 /EHsc)
endif()
enable_testing()
add_test(NAME unigram_xray_config_tests COMMAND unigram_xray_config_tests)

add_executable(unigram_xray_node_editor_tests node_editor_test.cpp)
target_compile_features(unigram_xray_node_editor_tests PRIVATE cxx_std_20)
target_include_directories(unigram_xray_node_editor_tests PRIVATE "${UNIGRAM_SOURCE}/Telegram/SourceFiles")
target_link_libraries(unigram_xray_node_editor_tests PRIVATE Qt6::Core)
add_test(NAME unigram_xray_node_editor_tests COMMAND unigram_xray_node_editor_tests)

add_executable(unigram_xray_qr_import_tests qr_import_test.cpp
    "${UNIGRAM_SOURCE}/Telegram/SourceFiles/unigram/settings/chat_qr.cpp"
    "${UNIGRAM_SOURCE}/Telegram/ThirdParty/QR/cpp/qrcodegen.cpp"
    "${UNIGRAM_SOURCE}/Telegram/ThirdParty/unigram_quirc/lib/quirc.c"
    "${UNIGRAM_SOURCE}/Telegram/ThirdParty/unigram_quirc/lib/identify.c"
    "${UNIGRAM_SOURCE}/Telegram/ThirdParty/unigram_quirc/lib/decode.c"
    "${UNIGRAM_SOURCE}/Telegram/ThirdParty/unigram_quirc/lib/version_db.c")
target_compile_features(unigram_xray_qr_import_tests PRIVATE cxx_std_20)
target_include_directories(unigram_xray_qr_import_tests PRIVATE
    "${UNIGRAM_SOURCE}/Telegram/SourceFiles"
    "${UNIGRAM_SOURCE}/Telegram/ThirdParty/QR/cpp"
    "${UNIGRAM_SOURCE}/Telegram/ThirdParty/unigram_quirc/lib")
target_link_libraries(unigram_xray_qr_import_tests PRIVATE Qt6::Core Qt6::Gui)
qt_import_plugins(unigram_xray_qr_import_tests NO_DEFAULT)
if(MSVC)
    target_compile_options(unigram_xray_node_editor_tests PRIVATE /utf-8 /EHsc)
    target_compile_options(unigram_xray_qr_import_tests PRIVATE /utf-8 /EHsc)
endif()
add_test(NAME unigram_xray_qr_import_tests COMMAND unigram_xray_qr_import_tests)
