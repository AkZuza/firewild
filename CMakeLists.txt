cmake_minimum_required(VERSION 4.2)
project("TRASI")

set(CXX_STANDARD 23)
set(CXX_STANDARD_REQUIRED TRUE)

set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

file(GLOB_RECURSE TRASI_SOURCE_FILES "src/**.cpp" "src/**.h")
add_executable(trasi ${TRASI_SOURCE_FILES})
