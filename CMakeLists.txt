cmake_minimum_required(VERSION 3.20)

project(vfs_lab LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(vfs_hierarchy STATIC
    src/virtual_file_system.cpp
)
target_include_directories(vfs_hierarchy PUBLIC include)
target_include_directories(vfs_hierarchy SYSTEM PUBLIC
    libs/avl_tree/include
    libs/sequence/include
)

add_library(workload_generator
    src/workload_generator.cpp
)
target_include_directories(workload_generator PUBLIC include)
target_include_directories(workload_generator SYSTEM PUBLIC libs/sequence/include)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_library(vfs_widgets STATIC
    src/vfs_search.cpp
    src/vfs_window.cpp
)
target_compile_definitions(vfs_widgets PRIVATE VFS_PROJECT_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(vfs_widgets PUBLIC
    Qt6::Widgets
    vfs_hierarchy
    workload_generator
)

add_executable(vfs_lab
    main.cpp
)
target_link_libraries(vfs_lab PRIVATE vfs_widgets)

include(CTest)
if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)

    add_executable(vfs_tests
        tests/dictionary_test.cpp
        tests/hash_map_test.cpp
        tests/name_index_test.cpp
        tests/virtual_file_system_test.cpp
        tests/workload_generator_test.cpp
    )
    target_include_directories(vfs_tests PRIVATE include)
    target_include_directories(vfs_tests SYSTEM PRIVATE
        libs/avl_tree/include
        libs/sequence/include
    )
    target_link_libraries(vfs_tests PRIVATE
        GTest::gtest_main
        vfs_hierarchy
        workload_generator
    )

    include(GoogleTest)
    gtest_discover_tests(vfs_tests)

    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(vfs_search_tests
        tests/vfs_search_test.cpp
    )
    target_include_directories(vfs_search_tests PRIVATE src)
    target_link_libraries(vfs_search_tests PRIVATE vfs_widgets Qt6::Test GTest::gtest)
    add_test(NAME vfs_search_tests COMMAND vfs_search_tests)
    set_tests_properties(vfs_search_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_test(NAME vfs_lab_starts COMMAND vfs_lab --smoke-test)
    set_tests_properties(vfs_lab_starts PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 10
    )
endif()
