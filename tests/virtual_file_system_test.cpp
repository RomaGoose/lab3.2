#include "virtual_file_system.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <stdexcept>
#include <variant>

TEST(virtual_file_system_test, resolves_root_by_absolute_path) {

    const virtual_file_system hierarchy;

    EXPECT_EQ(hierarchy.resolve("/"), virtual_file_system::root_id);
}

TEST(virtual_file_system_test, resolves_nested_directory_by_absolute_path) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto headers = hierarchy.create_directory(source, "include");

    EXPECT_EQ(hierarchy.resolve("/src/include"), headers);
}

TEST(virtual_file_system_test, resolves_relative_path_from_selected_directory) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto headers = hierarchy.create_directory(source, "include");

    EXPECT_EQ(hierarchy.resolve("include", source), headers);
}

TEST(virtual_file_system_test, resolves_dot_and_dot_dot_in_directory_path) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto headers = hierarchy.create_directory(source, "include");

    EXPECT_EQ(hierarchy.resolve("../.././../src//include/", headers), headers);
}

TEST(virtual_file_system_test, rejects_invalid_names) {

    virtual_file_system hierarchy;

    for (const auto* name : {"", ".", "..", "src/include"}) {
        EXPECT_THROW(hierarchy.create_directory(hierarchy.root_id, name), std::invalid_argument);
    }
}

TEST(virtual_file_system_test, links_one_physical_file_as_independent_inodes) {

    virtual_file_system hierarchy;
    const auto first = hierarchy.attach_file(hierarchy.root_id, "a.cpp", __FILE__);
    const auto second = hierarchy.attach_file(hierarchy.root_id, "b.cpp", __FILE__);

    EXPECT_NE(first, second);
}

TEST(virtual_file_system_test, reconstructs_full_path_from_inode) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto file = hierarchy.attach_file(source, "main.cpp", __FILE__);

    EXPECT_EQ(hierarchy.full_path(file), "/src/main.cpp");
}

TEST(virtual_file_system_test, assigns_sequential_inode_ids) {

    virtual_file_system hierarchy;
    hierarchy.create_directory(hierarchy.root_id, "src");

    EXPECT_EQ(hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__), 2u);
}

TEST(virtual_file_system_test, resolves_file_to_its_physical_path) {

    virtual_file_system hierarchy;
    hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__);
    const auto& file = hierarchy.at(hierarchy.resolve("/main.cpp"));

    EXPECT_EQ(std::get<std::filesystem::path>(file.contents), std::filesystem::path(__FILE__));
}

TEST(virtual_file_system_test, rejects_file_with_existing_directory_name) {

    virtual_file_system hierarchy;
    hierarchy.create_directory(hierarchy.root_id, "src");

    EXPECT_THROW(hierarchy.attach_file(hierarchy.root_id, "src", __FILE__), std::invalid_argument);
}

TEST(virtual_file_system_test, rejects_directory_with_existing_file_name) {

    virtual_file_system hierarchy;
    hierarchy.attach_file(hierarchy.root_id, "src", __FILE__);

    EXPECT_THROW(hierarchy.create_directory(hierarchy.root_id, "src"), std::invalid_argument);
}

TEST(virtual_file_system_test, keeps_original_inode_after_name_conflict) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    ASSERT_THROW(hierarchy.attach_file(hierarchy.root_id, "src", __FILE__), std::invalid_argument);

    EXPECT_EQ(hierarchy.resolve("/src"), source);
}

TEST(virtual_file_system_test, rejects_attachment_to_missing_physical_file) {

    virtual_file_system hierarchy;
    const auto missing_path = std::filesystem::path(__FILE__) / "missing";

    EXPECT_THROW(
        hierarchy.attach_file(hierarchy.root_id, "missing", missing_path), std::invalid_argument
    );
}

TEST(virtual_file_system_test, rejects_attachment_to_physical_directory) {

    virtual_file_system hierarchy;
    const auto physical_directory = std::filesystem::path(__FILE__).parent_path();

    EXPECT_THROW(
        hierarchy.attach_file(hierarchy.root_id, "src", physical_directory), std::invalid_argument
    );
}

TEST(virtual_file_system_test, rejects_file_as_parent) {

    virtual_file_system hierarchy;
    const auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__);

    EXPECT_THROW(hierarchy.create_directory(file, "include"), std::invalid_argument);
}

TEST(virtual_file_system_test, rejects_path_traversal_through_file) {

    virtual_file_system hierarchy;
    hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__);

    for (const auto* path : {"/main.cpp/", "/main.cpp/child", "/main.cpp/.."}) {
        EXPECT_THROW(hierarchy.resolve(path), std::invalid_argument);
    }
}

TEST(virtual_file_system_test, matches_utf8_names_case_sensitively) {

    virtual_file_system hierarchy;
    hierarchy.create_directory(hierarchy.root_id, "Каталог");

    EXPECT_THROW(hierarchy.resolve("/каталог"), std::out_of_range);
}

TEST(virtual_file_system_test, rejects_unknown_inode_id) {

    const virtual_file_system hierarchy;

    EXPECT_THROW(hierarchy.at(hierarchy.root_id + 1), std::out_of_range);
}
