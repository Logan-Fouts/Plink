cmake_minimum_required(VERSION 3.20)
project(plink_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # for clang-tidy / clangd
enable_testing()

set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)

add_library(unity STATIC ../lib/Unity/src/unity.c)
target_include_directories(unity PUBLIC ../lib/Unity/src)

# plink_add_test(<name> <test source> <sources under test and fakes>...)
# Builds one Unity test executable and registers it with CTest.
function(plink_add_test name)
  add_executable(${name} ${ARGN})
  target_include_directories(${name} PRIVATE ${SRC} ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(${name} PRIVATE -Wall -Wextra -Wundef -Werror)
  target_link_libraries(${name} PRIVATE unity m)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

plink_add_test(test_button     input/test_button.c     ${SRC}/input/button.c)
plink_add_test(test_encoder    input/test_encoder.c    ${SRC}/input/encoder.c)
plink_add_test(test_pushbutton input/test_pushbutton.c ${SRC}/input/push_button.c)
plink_add_test(test_mux        input/test_mux.c        ${SRC}/input/mux.c
               fakes/mux_hw_fake.c fakes/utils_hw_fake.c)
plink_add_test(test_looper     midi/test_looper.c      ${SRC}/midi/looper.c)
plink_add_test(test_ghost      midi/test_ghost.c       ${SRC}/midi/ghost.c)
