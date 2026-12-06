cmake_minimum_required(VERSION 3.20)

project(vfs_lab LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_executable(vfs_lab
    main.cpp
)

include(CTest)
if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)

    add_executable(vfs_tests
        tests/dictionary_test.cpp
        tests/hash_map_test.cpp
    )
    target_include_directories(vfs_tests PRIVATE include)
    target_include_directories(vfs_tests SYSTEM PRIVATE
        libs/avl_tree/include
        libs/sequence/include
    )
    target_link_libraries(vfs_tests PRIVATE GTest::gtest_main)

    include(GoogleTest)
    gtest_discover_tests(vfs_tests)

    add_test(NAME vfs_lab_starts COMMAND vfs_lab)
endif()
