cmake_minimum_required(VERSION 3.22)
project(LunarIcon LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    preloader_android
    GIT_REPOSITORY https://https://github.comLiteLDev/preloader-android.git
    GIT_TAG main
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(preloader_android)

add_library(OsLunarTagNative SHARED
    src/OsLunarTag.cpp
)

target_include_directories(OsLunarTagNative PRIVATE
    ${preloader_android_SOURCE_DIR}/include
)
target_compile_options(OsLunarTagNative PRIVATE -O2 -Wall -Wextra)
target_link_libraries(OsLunarTagNative PRIVATE dl log)
