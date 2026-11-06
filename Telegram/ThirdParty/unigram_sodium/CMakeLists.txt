cmake_minimum_required(VERSION 3.20)

set(unigram_sodium_archive "${CMAKE_CURRENT_SOURCE_DIR}/libsodium-1.0.22.tar.gz")
file(SHA256 "${unigram_sodium_archive}" unigram_sodium_sha256)
if(NOT unigram_sodium_sha256 STREQUAL "adbdd8f16149e81ac6078a03aca6fc03b592b89ef7b5ed83841c086191be3349")
    message(FATAL_ERROR "Pinned libsodium archive checksum mismatch")
endif()
set(unigram_sodium_source "${CMAKE_CURRENT_BINARY_DIR}/source/libsodium-1.0.22")
if(NOT EXISTS "${unigram_sodium_source}/src/libsodium/sodium/core.c")
    file(ARCHIVE_EXTRACT INPUT "${unigram_sodium_archive}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
endif()
configure_file("${unigram_sodium_source}/builds/msvc/version.h"
    "${unigram_sodium_source}/src/libsodium/include/sodium/version.h" COPYONLY)
file(GLOB_RECURSE unigram_sodium_sources CONFIGURE_DEPENDS "${unigram_sodium_source}/src/libsodium/*.c")
add_library(unigram_sodium STATIC ${unigram_sodium_sources})
set_target_properties(unigram_sodium PROPERTIES C_STANDARD 11 POSITION_INDEPENDENT_CODE ON
    INTERPROCEDURAL_OPTIMIZATION OFF C_VISIBILITY_PRESET hidden)
target_include_directories(unigram_sodium PUBLIC "${unigram_sodium_source}/src/libsodium/include"
    PRIVATE "${unigram_sodium_source}/src/libsodium/include/sodium")
target_compile_definitions(unigram_sodium PUBLIC SODIUM_STATIC PRIVATE CONFIGURED=1
    HAVE_STDINT_H=1 HAVE_INTTYPES_H=1)
if(MSVC)
    target_compile_options(unigram_sodium PRIVATE /O2)
    target_link_libraries(unigram_sodium PRIVATE bcrypt)
else()
    target_compile_options(unigram_sodium PRIVATE -O2 -fno-lto -fno-strict-aliasing -fwrapv)
    target_compile_definitions(unigram_sodium PRIVATE _GNU_SOURCE=1
        HAVE_PTHREAD=1 HAVE_NANOSLEEP=1 HAVE_GETPID=1 HAVE_RAISE=1
        HAVE_SYSCONF=1 HAVE_MMAP=1 HAVE_MLOCK=1 HAVE_MPROTECT=1
        HAVE_MADVISE=1 HAVE_SYS_MMAN_H=1 HAVE_POSIX_MEMALIGN=1
        HAVE_CATCHABLE_ABRT=1 HAVE_CATCHABLE_SEGV=1)
    find_package(Threads REQUIRED)
    target_link_libraries(unigram_sodium PRIVATE Threads::Threads)
endif()
