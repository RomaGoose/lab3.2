#include "virtual_file_system.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <random>
#include <stdexcept>
#include <utility>

namespace {

void expect_inode_ids(
    const array_sequence<inode_id>& matches, std::initializer_list<inode_id> expected
) {

    ASSERT_EQ(matches.size(), expected.size());
    for (const auto id : expected) {
        EXPECT_EQ(std::count(matches.begin(), matches.end(), id), 1);
    }
}

void expect_exact(
    const virtual_file_system& hierarchy, const std::string& key,
    std::initializer_list<inode_id> expected
) {

    expect_inode_ids(hierarchy.avl_index().find_exact(key), expected);
    expect_inode_ids(hierarchy.hash_index().find_exact(key), expected);
}

class physical_file_test : public testing::Test {
    protected:
        std::filesystem::path directory;
        std::filesystem::path original_file;

        void SetUp() override {

            const auto temp = std::filesystem::temp_directory_path();
            std::random_device random;
            std::filesystem::path candidate;
            do {
                candidate = temp / ("vfs-test-" + std::to_string(random()));
            } while (!std::filesystem::create_directory(candidate));
            directory = std::move(candidate);

            original_file = directory / "original.txt";
            std::ofstream output(original_file);
            ASSERT_TRUE(output << "original contents\n");
        }

        void TearDown() override {
            if (directory.empty()) return;

            std::error_code error;
            std::filesystem::remove_all(directory, error);
        }
};

}

TEST(virtual_file_system_test, indexes_created_directories_with_a_trailing_slash) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");

    expect_exact(hierarchy, "src/", {source});
}

TEST(virtual_file_system_test, shrinks_hash_index_to_fit_remaining_unique_keys) {

    virtual_file_system hierarchy;
    const auto removed = hierarchy.create_directory(hierarchy.root_id, "prune");
    const auto kept = hierarchy.create_directory(hierarchy.root_id, "keep");
    const auto shared = hierarchy.create_directory(kept, "shared");
    for (const auto* name : {"first", "second", "third"}) {
        hierarchy.create_directory(kept, name);
    }
    hierarchy.create_directory(removed, "shared");
    for (auto number = 0; number < 64; ++number) {
        hierarchy.create_directory(removed, std::to_string(number));
    }

    hierarchy.remove(removed);

    EXPECT_EQ(hierarchy.hash_index().capacity(), 16u);
    expect_exact(hierarchy, "shared/", {shared});
}

TEST(virtual_file_system_test, shrinks_empty_hash_index_to_initial_capacity) {

    virtual_file_system hierarchy;
    const auto initial_capacity = hierarchy.hash_index().capacity();
    const auto removed = hierarchy.create_directory(hierarchy.root_id, "prune");
    for (auto number = 0; number < 64; ++number) {
        hierarchy.create_directory(removed, std::to_string(number));
    }

    hierarchy.remove(removed);

    EXPECT_EQ(hierarchy.hash_index().capacity(), initial_capacity);
}

TEST(virtual_file_system_test, renames_directory_and_replaces_its_index_key) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto file = hierarchy.attach_file(source, "main.cpp", __FILE__);

    hierarchy.rename(source, "app");

    EXPECT_THROW(hierarchy.resolve("/src"), std::out_of_range);
    EXPECT_EQ(hierarchy.resolve("/app"), source);
    EXPECT_EQ(hierarchy.full_path(file), "/app/main.cpp");
    expect_exact(hierarchy, "src/", {});
    expect_exact(hierarchy, "app/", {source});
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, moves_directory_without_changing_descendant_index_keys) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto tests = hierarchy.create_directory(hierarchy.root_id, "tests");
    const auto source_file = hierarchy.attach_file(source, "main.cpp", __FILE__);
    const auto test_file = hierarchy.attach_file(tests, "main.cpp", __FILE__);

    hierarchy.move(source, tests);

    EXPECT_THROW(hierarchy.resolve("/src/main.cpp"), std::out_of_range);
    EXPECT_EQ(hierarchy.resolve("/tests/src/main.cpp"), source_file);
    EXPECT_EQ(hierarchy.full_path(source_file), "/tests/src/main.cpp");
    expect_exact(hierarchy, "src/", {source});
    expect_exact(hierarchy, "main.cpp", {source_file, test_file});
}

TEST(virtual_file_system_test, rebinds_file_without_changing_its_virtual_entry) {

    virtual_file_system hierarchy;
    const auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__);
    const auto other_path = std::filesystem::path(__FILE__).parent_path() / "name_index_test.cpp";

    hierarchy.rebind(file, other_path);

    EXPECT_EQ(std::get<std::filesystem::path>(hierarchy.at(file).contents), other_path);
    EXPECT_EQ(hierarchy.resolve("/main.cpp"), file);
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, removes_only_deleted_inodes_from_both_search_indexes) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto tests = hierarchy.create_directory(hierarchy.root_id, "tests");
    const auto source_file = hierarchy.attach_file(source, "main.cpp", __FILE__);
    const auto test_file = hierarchy.attach_file(tests, "main.cpp", __FILE__);
    hierarchy.move(source, tests);
    expect_exact(hierarchy, "main.cpp", {source_file, test_file});

    hierarchy.remove(source);

    EXPECT_THROW(hierarchy.resolve("/tests/src/main.cpp"), std::out_of_range);
    EXPECT_EQ(hierarchy.resolve("/tests/main.cpp"), test_file);
    expect_exact(hierarchy, "src/", {});
    expect_exact(hierarchy, "main.cpp", {test_file});

    hierarchy.remove(test_file);

    expect_exact(hierarchy, "main.cpp", {});
    EXPECT_EQ(hierarchy.avl_index().find_prefix("main").size(), 0u);
    EXPECT_EQ(hierarchy.hash_index().find_prefix("main").size(), 0u);
}

TEST(virtual_file_system_test, excludes_root_from_global_search) {

    const virtual_file_system hierarchy;

    expect_exact(hierarchy, "/", {});
    EXPECT_EQ(hierarchy.avl_index().find_prefix("").size(), 0u);
    EXPECT_EQ(hierarchy.hash_index().find_prefix("").size(), 0u);
}

TEST(virtual_file_system_test, rejects_mutations_of_the_root_directory) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");

    EXPECT_THROW(hierarchy.rename(hierarchy.root_id, "app"), std::invalid_argument);
    EXPECT_THROW(hierarchy.move(hierarchy.root_id, source), std::invalid_argument);
    EXPECT_THROW(hierarchy.remove(hierarchy.root_id), std::invalid_argument);
    EXPECT_EQ(hierarchy.resolve("/src"), source);
    expect_exact(hierarchy, "src/", {source});
}

TEST(virtual_file_system_test, keeps_subtree_after_rejecting_a_cyclic_move) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto nested = hierarchy.create_directory(source, "nested");

    EXPECT_THROW(hierarchy.move(source, source), std::invalid_argument);
    EXPECT_THROW(hierarchy.move(source, nested), std::invalid_argument);
    EXPECT_EQ(hierarchy.resolve("/src/nested"), nested);
    expect_exact(hierarchy, "src/", {source});
    expect_exact(hierarchy, "nested/", {nested});
}

TEST(virtual_file_system_test, keeps_file_after_moving_it_to_its_current_parent) {

    virtual_file_system hierarchy;
    const auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__);

    hierarchy.move(file, hierarchy.root_id);

    EXPECT_EQ(hierarchy.resolve("/main.cpp"), file);
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, keeps_old_name_and_both_indexes_after_rename_conflict) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__);

    EXPECT_THROW(hierarchy.rename(file, "src"), std::invalid_argument);

    EXPECT_EQ(hierarchy.resolve("/src"), source);
    EXPECT_EQ(hierarchy.resolve("/main.cpp"), file);
    expect_exact(hierarchy, "src/", {source});
    expect_exact(hierarchy, "src", {});
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, keeps_both_paths_and_indexes_after_move_conflict) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto tests = hierarchy.create_directory(hierarchy.root_id, "tests");
    const auto file = hierarchy.attach_file(source, "main.cpp", __FILE__);
    const auto occupied = hierarchy.create_directory(tests, "main.cpp");

    EXPECT_THROW(hierarchy.move(file, tests), std::invalid_argument);

    EXPECT_EQ(hierarchy.resolve("/src/main.cpp"), file);
    EXPECT_EQ(hierarchy.resolve("/tests/main.cpp"), occupied);
    expect_exact(hierarchy, "main.cpp", {file});
    expect_exact(hierarchy, "main.cpp/", {occupied});
}

TEST(virtual_file_system_test, preserves_binding_after_rejecting_missing_physical_file) {

    virtual_file_system hierarchy;
    const auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__);
    const auto missing_path = std::filesystem::path(__FILE__) / "missing";

    EXPECT_THROW(hierarchy.rebind(file, missing_path), std::invalid_argument);

    EXPECT_EQ(std::get<std::filesystem::path>(hierarchy.at(file).contents),
              std::filesystem::path(__FILE__));
    EXPECT_EQ(hierarchy.resolve("/main.cpp"), file);
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, does_not_reuse_inode_ids_after_removing_a_subtree) {

    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto nested = hierarchy.create_directory(source, "nested");
    const auto file = hierarchy.attach_file(nested, "main.cpp", __FILE__);

    hierarchy.remove(source);
    const auto replacement = hierarchy.create_directory(hierarchy.root_id, "src");

    EXPECT_EQ(replacement, file + 1);
    for (const auto removed : {source, nested, file}) {
        EXPECT_THROW(hierarchy.at(removed), std::out_of_range);
        EXPECT_THROW(hierarchy.rename(removed, "new"), std::out_of_range);
        EXPECT_THROW(hierarchy.remove(removed), std::out_of_range);
    }
}

TEST_F(physical_file_test, preserves_physical_files_across_virtual_mutations) {

    const auto replacement_file = directory / "replacement.txt";
    {
        std::ofstream output(replacement_file);
        ASSERT_TRUE(output << "replacement contents\n");
    }
    virtual_file_system hierarchy;
    const auto source = hierarchy.create_directory(hierarchy.root_id, "src");
    const auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", original_file);

    hierarchy.rename(file, "app.cpp");
    hierarchy.move(file, source);
    hierarchy.rebind(file, replacement_file);
    hierarchy.remove(source);

    std::ifstream original(original_file);
    std::ifstream replacement(replacement_file);
    std::string contents;
    ASSERT_TRUE(std::getline(original, contents));
    EXPECT_EQ(contents, "original contents");
    ASSERT_TRUE(std::getline(replacement, contents));
    EXPECT_EQ(contents, "replacement contents");
}

TEST_F(physical_file_test, removes_virtual_entry_after_physical_file_disappears) {

    virtual_file_system hierarchy;
    const auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", original_file);
    ASSERT_TRUE(std::filesystem::remove(original_file));

    hierarchy.remove(file);

    EXPECT_THROW(hierarchy.resolve("/main.cpp"), std::out_of_range);
    expect_exact(hierarchy, "main.cpp", {});
}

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
