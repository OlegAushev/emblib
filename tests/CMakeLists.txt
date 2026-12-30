cmake_minimum_required(VERSION 3.25)
project(emblib_tests LANGUAGES CXX)
enable_testing()

# The firmware compiles the static assertions as part of the object library.
# Build them in the minimum supported language mode on the host as well.
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
file(GLOB fsm_tests CONFIGURE_DEPENDS ../emb/fsm/test/*.cpp)
add_library(fsm_static OBJECT ${fsm_tests})
target_include_directories(fsm_static PRIVATE ..)

file(GLOB signal_tests CONFIGURE_DEPENDS ../emb/experimental/signal/test/*.cpp)
add_library(signal_static OBJECT ../emb/test/pipe_test.cpp ${signal_tests})
target_include_directories(signal_static PRIVATE ..)

# Each contract violation must reach the terminate handler even with NDEBUG.
add_executable(fsm_contract fsm/contract.cpp fsm/handlers.cpp)
target_compile_definitions(fsm_contract PRIVATE NDEBUG)
target_include_directories(fsm_contract PRIVATE ..)
foreach(test IN ITEMS active_destructor double_start inactive_stop inactive_process
        inactive_visit inactive_walk inactive_fold recursive_process nested_stop
        root_ctor root_dtor child_ctor_path child_ctor_node child_dtor_path
        child_dtor_node visitor_exception)
    add_test(NAME fsm_${test} COMMAND fsm_contract ${test})
endforeach()
