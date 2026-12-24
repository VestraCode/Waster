cmake_minimum_required(VERSION 3.20)
project(Waster CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

find_package(imgui CONFIG REQUIRED)
find_package(minhook CONFIG REQUIRED)

add_library(Waster SHARED main.cpp)
target_link_libraries(Waster PRIVATE imgui::imgui minhook::minhook opengl32)
