cmake_minimum_required(VERSION 3.22)
project(LunarIcon LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(OsLunarTagNative SHARED
    src/OsLunarTag.cpp
)

target_include_directories(OsLunarTagNative PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/preloader-android/include
)
target_compile_options(OsLunarTagNative PRIVATE -O2 -Wall -Wextra)
target_link_libraries(OsLunarTagNative PRIVATE dl log)
