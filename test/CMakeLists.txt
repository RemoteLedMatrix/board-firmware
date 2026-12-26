cmake_minimum_required(VERSION 3.16)
project(board-firmware-tests C CXX)

set(CMAKE_CXX_STANDARD 20)
set(LUA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../components/lua/src)
set(MAIN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../main)

file(GLOB LUA_SOURCES ${LUA_DIR}/*.c)

add_executable(tests tests.cpp ${MAIN_DIR}/layout.cpp ${MAIN_DIR}/pattern.cpp ${LUA_SOURCES})
target_include_directories(tests PRIVATE ${LUA_DIR} ${MAIN_DIR})
target_compile_definitions(tests PRIVATE LUAI_MAXCCALLS=60)
target_compile_options(tests PRIVATE -Wall -Wextra -fsanitize=address,undefined)
target_link_options(tests PRIVATE -fsanitize=address,undefined)
target_link_libraries(tests PRIVATE m)

enable_testing()
add_test(NAME tests COMMAND tests)
