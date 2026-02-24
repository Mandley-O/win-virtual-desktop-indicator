cmake_minimum_required(VERSION 3.16)
project(DesktopNameDisplay LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(DesktopNameDisplay WIN32 main.cpp)

target_compile_definitions(DesktopNameDisplay PRIVATE UNICODE _UNICODE)
target_link_libraries(DesktopNameDisplay PRIVATE ole32 shell32 user32 gdi32)

# Optimize release builds
if(MSVC)
    target_compile_options(DesktopNameDisplay PRIVATE /W4 /O2)
endif()
