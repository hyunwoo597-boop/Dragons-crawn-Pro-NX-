cmake_minimum_required(VERSION 3.22.1)
project(voicecloneai CXX)
set(CMAKE_CXX_STANDARD 17)
# engine/ 는 빌드 전에 tools/fetch_engine.sh 가 채운다.
set(ENGINE "${CMAKE_CURRENT_SOURCE_DIR}/../../../engine")
add_library(neutts SHARED IMPORTED)
set_target_properties(neutts PROPERTIES
    IMPORTED_LOCATION "${ENGINE}/jniLibs/${ANDROID_ABI}/libneutts.so"
    INTERFACE_INCLUDE_DIRECTORIES "${ENGINE}/include")
add_library(voicecloneai SHARED engine_jni.cpp)
target_compile_options(voicecloneai PRIVATE -Wall -Wextra -fvisibility=hidden)
target_link_libraries(voicecloneai PRIVATE neutts)
