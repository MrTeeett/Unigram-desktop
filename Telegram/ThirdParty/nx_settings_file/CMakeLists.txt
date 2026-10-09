cmake_minimum_required(VERSION 3.20)
project(nx_settings_file LANGUAGES C CXX)
add_subdirectory(../nx_sodium sodium)
add_library(nx_settings_file_crypto STATIC settings_file_crypto.c settings_sync_crypto.c)
set_target_properties(nx_settings_file_crypto PROPERTIES
    C_STANDARD 11 POSITION_INDEPENDENT_CODE ON INTERPROCEDURAL_OPTIMIZATION OFF)
target_include_directories(nx_settings_file_crypto PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nx_settings_file_crypto PUBLIC nx_sodium)
if(NOT MSVC)
    target_compile_options(nx_settings_file_crypto PRIVATE -fno-lto)
endif()

