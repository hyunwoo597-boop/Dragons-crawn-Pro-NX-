cmake_minimum_required(VERSION 3.22)
project(ps4nx C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# installer/source is the converter shared with the Switch installer; Mbed TLS is cloned by CI (see android.yml).
set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../installer/source)
set(MBEDTLS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls CACHE PATH "Mbed TLS source")
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
add_subdirectory(${MBEDTLS_DIR} mbedtls EXCLUDE_FROM_ALL)
add_library(ps4nx SHARED
    ps4nx_jni.c
    ${SRC}/convert.c ${SRC}/prompts.c ${SRC}/gamesrc.c ${SRC}/pkg.c ${SRC}/pipe.c ${SRC}/bootimg.c
    ${SRC}/ps4mod.c ${SRC}/nsp.c ${SRC}/icon.c ${SRC}/log.c ${SRC}/px_crypto_mbed.c)
target_include_directories(ps4nx PRIVATE ${SRC})
target_compile_definitions(ps4nx PRIVATE PX_CRYPTO_MBED _FILE_OFFSET_BITS=64)
target_compile_options(ps4nx PRIVATE -O2 -w)
target_link_libraries(ps4nx PRIVATE mbedcrypto z m log)
