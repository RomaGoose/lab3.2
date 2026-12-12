#include "virtual_file_system.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <random>
#include <utility>

namespace {

void expect_inode_ids(
    const array_sequence<inode_id>& matches, std::initializer_list<inode_id> expected
) {

    ASSERT_EQ(matches.size(), expected.size());
    for (auto id : expected) {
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

            auto temp = std::filesystem::temp_directory_path();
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
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();

    expect_exact(hierarchy, "src/", {source});
}

TEST(virtual_file_system_test, shrinks_hash_index_to_fit_remaining_unique_keys) {

    virtual_file_system hierarchy;
    auto removed = hierarchy.create_directory(hierarchy.root_id, "prune").value();
    auto kept = hierarchy.create_directory(hierarchy.root_id, "keep").value();
    auto shared = hierarchy.create_directory(kept, "shared").value();
    for (const auto* name : {"first", "second", "third"}) {
        ASSERT_TRUE(hierarchy.create_directory(kept, name));
    }
    ASSERT_TRUE(hierarchy.create_directory(removed, "shared"));
    for (auto number = 0; number < 64; ++number) {
        ASSERT_TRUE(hierarchy.create_directory(removed, std::to_string(number)));
    }

    ASSERT_TRUE(hierarchy.remove(removed));

    EXPECT_EQ(hierarchy.hash_index().capacity(), 16u);
    expect_exact(hierarchy, "shared/", {shared});
}

TEST(virtual_file_system_test, shrinks_empty_hash_index_to_initial_capacity) {

    virtual_file_system hierarchy;
    auto initial_capacity = hierarchy.hash_index().capacity();
    auto removed = hierarchy.create_directory(hierarchy.root_id, "prune").value();
    for (auto number = 0; number < 64; ++number) {
        ASSERT_TRUE(hierarchy.create_directory(removed, std::to_string(number)));
    }

    ASSERT_TRUE(hierarchy.remove(removed));

    EXPECT_EQ(hierarchy.hash_index().capacity(), initial_capacity);
}

TEST(virtual_file_system_test, renames_directory_and_replaces_its_index_key) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto file = hierarchy.attach_file(source, "main.cpp", __FILE__).value();

    ASSERT_TRUE(hierarchy.rename(source, "app"));

    EXPECT_EQ(hierarchy.resolve("/src"), std::unexpected(vfs_error::path_not_found));
    EXPECT_EQ(hierarchy.resolve("/app"), source);
    EXPECT_EQ(hierarchy.full_path(file), "/app/main.cpp");
    expect_exact(hierarchy, "src/", {});
    expect_exact(hierarchy, "app/", {source});
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, moves_directory_without_changing_descendant_index_keys) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto tests = hierarchy.create_directory(hierarchy.root_id, "tests").value();
    auto source_file = hierarchy.attach_file(source, "main.cpp", __FILE__).value();
    auto test_file = hierarchy.attach_file(tests, "main.cpp", __FILE__).value();

    ASSERT_TRUE(hierarchy.move(source, tests));

    EXPECT_EQ(hierarchy.resolve("/src/main.cpp"), std::unexpected(vfs_error::path_not_found));
    EXPECT_EQ(hierarchy.resolve("/tests/src/main.cpp"), source_file);
    EXPECT_EQ(hierarchy.full_path(source_file), "/tests/src/main.cpp");
    expect_exact(hierarchy, "src/", {source});
    expect_exact(hierarchy, "main.cpp", {source_file, test_file});
}

TEST(virtual_file_system_test, rebinds_file_without_changing_its_virtual_entry) {

    virtual_file_system hierarchy;
    auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__).value();
    auto other_path = std::filesystem::path(__FILE__).parent_path() / "name_index_test.cpp";

    ASSERT_TRUE(hierarchy.rebind(file, other_path));

    EXPECT_EQ(std::get<std::filesystem::path>(hierarchy.at(file).value().get().contents), other_path);
    EXPECT_EQ(hierarchy.resolve("/main.cpp"), file);
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, removes_only_deleted_inodes_from_both_search_indexes) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto tests = hierarchy.create_directory(hierarchy.root_id, "tests").value();
    auto source_file = hierarchy.attach_file(source, "main.cpp", __FILE__).value();
    auto test_file = hierarchy.attach_file(tests, "main.cpp", __FILE__).value();
    ASSERT_TRUE(hierarchy.move(source, tests));
    expect_exact(hierarchy, "main.cpp", {source_file, test_file});

    ASSERT_TRUE(hierarchy.remove(source));

    EXPECT_EQ(hierarchy.resolve("/tests/src/main.cpp"), std::unexpected(vfs_error::path_not_found));
    EXPECT_EQ(hierarchy.resolve("/tests/main.cpp"), test_file);
    expect_exact(hierarchy, "src/", {});
    expect_exact(hierarchy, "main.cpp", {test_file});

    ASSERT_TRUE(hierarchy.remove(test_file));

    expect_exact(hierarchy, "main.cpp", {});
    EXPECT_EQ(hierarchy.avl_index().find_prefix("main").size(), 0u);
    EXPECT_EQ(hierarchy.hash_index().find_prefix("main").size(), 0u);
}

TEST(virtual_file_system_test, excludes_root_from_global_search) {

    virtual_file_system hierarchy;

    expect_exact(hierarchy, "/", {});
    EXPECT_EQ(hierarchy.avl_index().find_prefix("").size(), 0u);
    EXPECT_EQ(hierarchy.hash_index().find_prefix("").size(), 0u);
}

TEST(virtual_file_system_test, rejects_mutations_of_the_root_directory) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();

    EXPECT_EQ(hierarchy.rename(hierarchy.root_id, "app"),
              std::unexpected(vfs_error::root_protected));
    EXPECT_EQ(hierarchy.move(hierarchy.root_id, source),
              std::unexpected(vfs_error::root_protected));
    EXPECT_EQ(hierarchy.rebind(hierarchy.root_id, __FILE__),
              std::unexpected(vfs_error::root_protected));
    EXPECT_EQ(hierarchy.remove(hierarchy.root_id), std::unexpected(vfs_error::root_protected));
    EXPECT_EQ(hierarchy.resolve("/src"), source);
    expect_exact(hierarchy, "src/", {source});
}

TEST(virtual_file_system_test, keeps_subtree_after_rejecting_a_cyclic_move) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto nested = hierarchy.create_directory(source, "nested").value();

    EXPECT_EQ(hierarchy.move(source, source), std::unexpected(vfs_error::directory_cycle));
    EXPECT_EQ(hierarchy.move(source, nested), std::unexpected(vfs_error::directory_cycle));
    EXPECT_EQ(hierarchy.resolve("/src/nested"), nested);
    expect_exact(hierarchy, "src/", {source});
    expect_exact(hierarchy, "nested/", {nested});
}

TEST(virtual_file_system_test, keeps_file_after_moving_it_to_its_current_parent) {

    virtual_file_system hierarchy;
    auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__).value();

    ASSERT_TRUE(hierarchy.move(file, hierarchy.root_id));

    EXPECT_EQ(hierarchy.resolve("/main.cpp"), file);
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, keeps_old_name_and_both_indexes_after_rename_conflict) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__).value();

    EXPECT_EQ(hierarchy.rename(file, "src"), std::unexpected(vfs_error::name_taken));

    EXPECT_EQ(hierarchy.resolve("/src"), source);
    EXPECT_EQ(hierarchy.resolve("/main.cpp"), file);
    expect_exact(hierarchy, "src/", {source});
    expect_exact(hierarchy, "src", {});
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, keeps_both_paths_and_indexes_after_move_conflict) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto tests = hierarchy.create_directory(hierarchy.root_id, "tests").value();
    auto file = hierarchy.attach_file(source, "main.cpp", __FILE__).value();
    auto occupied = hierarchy.create_directory(tests, "main.cpp").value();

    EXPECT_EQ(hierarchy.move(file, tests), std::unexpected(vfs_error::name_taken));

    EXPECT_EQ(hierarchy.resolve("/src/main.cpp"), file);
    EXPECT_EQ(hierarchy.resolve("/tests/main.cpp"), occupied);
    expect_exact(hierarchy, "main.cpp", {file});
    expect_exact(hierarchy, "main.cpp/", {occupied});
    expect_inode_ids(hierarchy.avl_index().find_prefix("main"), {file, occupied});
    expect_inode_ids(hierarchy.hash_index().find_prefix("main"), {file, occupied});
}

TEST(virtual_file_system_test, preserves_binding_after_rejecting_missing_physical_file) {

    virtual_file_system hierarchy;
    auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__).value();
    auto missing_path = std::filesystem::path(__FILE__) / "missing";

    EXPECT_EQ(hierarchy.rebind(file, missing_path),
              std::unexpected(vfs_error::invalid_physical_file));

    EXPECT_EQ(std::get<std::filesystem::path>(hierarchy.at(file).value().get().contents),
              std::filesystem::path(__FILE__));
    EXPECT_EQ(hierarchy.resolve("/main.cpp"), file);
    expect_exact(hierarchy, "main.cpp", {file});
}

TEST(virtual_file_system_test, does_not_reuse_inode_ids_after_removing_a_subtree) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto nested = hierarchy.create_directory(source, "nested").value();
    auto file = hierarchy.attach_file(nested, "main.cpp", __FILE__).value();

    ASSERT_TRUE(hierarchy.remove(source));
    auto replacement = hierarchy.create_directory(hierarchy.root_id, "src").value();

    EXPECT_EQ(replacement, file + 1);
}

TEST(virtual_file_system_test, reports_stale_inodes_when_reading_a_removed_subtree) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto nested = hierarchy.create_directory(source, "nested").value();
    auto file = hierarchy.attach_file(nested, "main.cpp", __FILE__).value();
    ASSERT_TRUE(hierarchy.remove(source));

    for (auto removed : {source, nested, file}) {
        EXPECT_EQ(hierarchy.at(removed), std::unexpected(vfs_error::stale_inode));
        EXPECT_EQ(hierarchy.full_path(removed), std::unexpected(vfs_error::stale_inode));
    }
}

TEST(virtual_file_system_test, rejects_mutations_of_a_removed_entry) {

    virtual_file_system hierarchy;
    auto removed = hierarchy.create_directory(hierarchy.root_id, "src").value();
    ASSERT_TRUE(hierarchy.remove(removed));

    EXPECT_EQ(hierarchy.rename(removed, "new"), std::unexpected(vfs_error::stale_inode));
    EXPECT_EQ(hierarchy.remove(removed), std::unexpected(vfs_error::stale_inode));
}

TEST(virtual_file_system_test, rejects_a_stale_start_for_a_relative_path) {

    virtual_file_system hierarchy;
    auto removed = hierarchy.create_directory(hierarchy.root_id, "src").value();
    ASSERT_TRUE(hierarchy.remove(removed));

    EXPECT_EQ(hierarchy.resolve("child", removed), std::unexpected(vfs_error::stale_inode));
}

TEST_F(physical_file_test, preserves_physical_files_across_virtual_mutations) {

    auto replacement_file = directory / "replacement.txt";
    {
        std::ofstream output(replacement_file);
        ASSERT_TRUE(output << "replacement contents\n");
    }
    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", original_file).value();

    ASSERT_TRUE(hierarchy.rename(file, "app.cpp"));
    ASSERT_TRUE(hierarchy.move(file, source));
    ASSERT_TRUE(hierarchy.rebind(file, replacement_file));
    ASSERT_TRUE(hierarchy.remove(source));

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
    auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", original_file).value();
    ASSERT_TRUE(std::filesystem::remove(original_file));

    ASSERT_TRUE(hierarchy.remove(file));

    EXPECT_EQ(hierarchy.resolve("/main.cpp"), std::unexpected(vfs_error::path_not_found));
    expect_exact(hierarchy, "main.cpp", {});
}

TEST(virtual_file_system_test, resolves_root_by_absolute_path) {

    virtual_file_system hierarchy;

    EXPECT_EQ(hierarchy.resolve("/"), virtual_file_system::root_id);
}

TEST(virtual_file_system_test, resolves_nested_directory_by_absolute_path) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto headers = hierarchy.create_directory(source, "include").value();

    EXPECT_EQ(hierarchy.resolve("/src/include"), headers);
}

TEST(virtual_file_system_test, resolves_relative_path_from_selected_directory) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto headers = hierarchy.create_directory(source, "include").value();

    EXPECT_EQ(hierarchy.resolve("include", source), headers);
}

TEST(virtual_file_system_test, resolves_dot_and_dot_dot_in_directory_path) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto headers = hierarchy.create_directory(source, "include").value();

    EXPECT_EQ(hierarchy.resolve("../.././../src//include/", headers), headers);
}

TEST(virtual_file_system_test, rejects_invalid_names) {

    virtual_file_system hierarchy;

    for (const auto* name : {"", ".", "..", "src/include"}) {
        EXPECT_EQ(hierarchy.create_directory(hierarchy.root_id, name),
                  std::unexpected(vfs_error::invalid_name));
    }
}

TEST(virtual_file_system_test, links_one_physical_file_as_independent_inodes) {

    virtual_file_system hierarchy;
    auto first = hierarchy.attach_file(hierarchy.root_id, "a.cpp", __FILE__).value();
    auto second = hierarchy.attach_file(hierarchy.root_id, "b.cpp", __FILE__).value();

    EXPECT_NE(first, second);
}

TEST(virtual_file_system_test, reconstructs_full_path_from_inode) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto file = hierarchy.attach_file(source, "main.cpp", __FILE__).value();

    EXPECT_EQ(hierarchy.full_path(file), "/src/main.cpp");
}

TEST(virtual_file_system_test, assigns_sequential_inode_ids) {

    virtual_file_system hierarchy;
    ASSERT_TRUE(hierarchy.create_directory(hierarchy.root_id, "src"));

    EXPECT_EQ(hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__), 2u);
}

TEST(virtual_file_system_test, resolves_file_to_its_physical_path) {

    virtual_file_system hierarchy;
    ASSERT_TRUE(hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__));
    auto id = hierarchy.resolve("/main.cpp").value();
    auto entry = hierarchy.at(id);
    const auto& file = entry.value().get();

    EXPECT_EQ(std::get<std::filesystem::path>(file.contents), std::filesystem::path(__FILE__));
}

TEST(virtual_file_system_test, rejects_file_with_existing_directory_name) {

    virtual_file_system hierarchy;
    ASSERT_TRUE(hierarchy.create_directory(hierarchy.root_id, "src"));

    EXPECT_EQ(hierarchy.attach_file(hierarchy.root_id, "src", __FILE__),
              std::unexpected(vfs_error::name_taken));
}

TEST(virtual_file_system_test, rejects_directory_with_existing_file_name) {

    virtual_file_system hierarchy;
    ASSERT_TRUE(hierarchy.attach_file(hierarchy.root_id, "src", __FILE__));

    EXPECT_EQ(hierarchy.create_directory(hierarchy.root_id, "src"),
              std::unexpected(vfs_error::name_taken));
}

TEST(virtual_file_system_test, keeps_original_inode_after_name_conflict) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    EXPECT_EQ(hierarchy.attach_file(hierarchy.root_id, "src", __FILE__),
              std::unexpected(vfs_error::name_taken));

    EXPECT_EQ(hierarchy.resolve("/src"), source);
    expect_exact(hierarchy, "src/", {source});
    expect_exact(hierarchy, "src", {});
}

TEST(virtual_file_system_test, rejects_attachment_to_missing_physical_file) {

    virtual_file_system hierarchy;
    auto missing_path = std::filesystem::path(__FILE__) / "missing";

    EXPECT_EQ(hierarchy.attach_file(hierarchy.root_id, "missing", missing_path),
              std::unexpected(vfs_error::invalid_physical_file));
}

TEST(virtual_file_system_test, rejects_attachment_to_physical_directory) {

    virtual_file_system hierarchy;
    auto physical_directory = std::filesystem::path(__FILE__).parent_path();

    EXPECT_EQ(hierarchy.attach_file(hierarchy.root_id, "src", physical_directory),
              std::unexpected(vfs_error::invalid_physical_file));
}

TEST(virtual_file_system_test, rejects_file_as_parent) {

    virtual_file_system hierarchy;
    auto file = hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__).value();

    EXPECT_EQ(hierarchy.create_directory(file, "include"),
              std::unexpected(vfs_error::not_a_directory));
}

TEST(virtual_file_system_test, rejects_path_traversal_through_file) {

    virtual_file_system hierarchy;
    ASSERT_TRUE(hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__));

    for (const auto* path : {"/main.cpp/", "/main.cpp/child", "/main.cpp/.."}) {
        EXPECT_EQ(hierarchy.resolve(path), std::unexpected(vfs_error::not_a_directory));
    }
}

TEST(virtual_file_system_test, matches_utf8_names_case_sensitively) {

    virtual_file_system hierarchy;
    ASSERT_TRUE(hierarchy.create_directory(hierarchy.root_id, "Каталог"));

    EXPECT_EQ(hierarchy.resolve("/каталог"), std::unexpected(vfs_error::path_not_found));
}

TEST(virtual_file_system_test, rejects_unknown_inode_id) {

    virtual_file_system hierarchy;

    EXPECT_EQ(hierarchy.at(hierarchy.root_id + 1), std::unexpected(vfs_error::unknown_inode));
}

TEST(virtual_file_system_test, rejects_rebinding_a_directory) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();

    EXPECT_EQ(hierarchy.rebind(source, __FILE__), std::unexpected(vfs_error::not_a_file));
}

TEST(virtual_file_system_test, completes_absolute_path_from_root) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    ASSERT_TRUE(hierarchy.attach_file(source, "main.cpp", __FILE__));
    ASSERT_TRUE(hierarchy.attach_file(source, "test.cpp", __FILE__));

    auto completions = hierarchy.complete_path("/src/ma", source);

    ASSERT_TRUE(completions);
    ASSERT_EQ(completions->size(), 1u);
    EXPECT_EQ((*completions)[0], "/src/main.cpp");
}

TEST(virtual_file_system_test, completes_relative_path_in_the_selected_branch) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto tests = hierarchy.create_directory(hierarchy.root_id, "tests").value();
    auto source_headers = hierarchy.create_directory(source, "include").value();
    auto test_headers = hierarchy.create_directory(tests, "include").value();
    ASSERT_TRUE(hierarchy.attach_file(source_headers, "mock.hpp", __FILE__));
    ASSERT_TRUE(hierarchy.attach_file(test_headers, "main.hpp", __FILE__));

    auto completions = hierarchy.complete_path("./include/m", tests);

    ASSERT_TRUE(completions);
    ASSERT_EQ(completions->size(), 1u);
    EXPECT_EQ((*completions)[0], "./include/main.hpp");
}

TEST(virtual_file_system_test, completes_directory_with_trailing_slash) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    ASSERT_TRUE(hierarchy.create_directory(source, "include"));

    auto completions = hierarchy.complete_path("../src/in", source);

    ASSERT_TRUE(completions);
    ASSERT_EQ(completions->size(), 1u);
    EXPECT_EQ((*completions)[0], "../src/include/");
}

TEST(virtual_file_system_test, completes_empty_component_with_all_immediate_children) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto headers = hierarchy.create_directory(source, "include").value();
    ASSERT_TRUE(hierarchy.attach_file(source, "main.cpp", __FILE__));
    ASSERT_TRUE(hierarchy.attach_file(headers, "main.hpp", __FILE__));

    auto completions = hierarchy.complete_path("/src/");
    array_sequence<std::string> expected{"/src/include/", "/src/main.cpp"};

    ASSERT_TRUE(completions);
    EXPECT_TRUE(std::is_permutation(
        completions->begin(), completions->end(), expected.begin(), expected.end()
    ));
}

TEST(virtual_file_system_test, returns_no_completions_for_unmatched_child_prefix) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    ASSERT_TRUE(hierarchy.attach_file(source, "Main.cpp", __FILE__));

    auto completions = hierarchy.complete_path("main", source);

    ASSERT_TRUE(completions);
    EXPECT_EQ(completions->size(), 0u);
}

TEST(virtual_file_system_test, reports_path_not_found_when_completing_unknown_parent) {

    virtual_file_system hierarchy;

    EXPECT_EQ(hierarchy.complete_path("/missing/ma"), std::unexpected(vfs_error::path_not_found));
}

TEST(virtual_file_system_test, reports_not_a_directory_when_completing_inside_file) {

    virtual_file_system hierarchy;
    ASSERT_TRUE(hierarchy.attach_file(hierarchy.root_id, "main.cpp", __FILE__));

    EXPECT_EQ(hierarchy.complete_path("/main.cpp/child"),
              std::unexpected(vfs_error::not_a_directory));
}

TEST(virtual_file_system_test, copies_directory_subtree_with_new_indexed_inodes) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto destination = hierarchy.create_directory(hierarchy.root_id, "backup").value();
    auto nested = hierarchy.create_directory(source, "nested").value();
    auto original = hierarchy.attach_file(nested, "main.cpp", __FILE__).value();

    auto copied = hierarchy.copy(source, destination);
    ASSERT_TRUE(copied);
    auto copied_file = hierarchy.resolve("/backup/src/nested/main.cpp");
    ASSERT_TRUE(copied_file);
    EXPECT_NE(*copied, source);
    EXPECT_NE(*copied_file, original);
    EXPECT_EQ(hierarchy.resolve("/src/nested/main.cpp"), original);
    auto copied_entry = hierarchy.at(*copied_file).value();
    auto original_entry = hierarchy.at(original).value();
    EXPECT_EQ(
        std::get<std::filesystem::path>(copied_entry.get().contents),
        std::get<std::filesystem::path>(original_entry.get().contents)
    );
    expect_exact(hierarchy, "src/", {source, *copied});
    expect_exact(hierarchy, "main.cpp", {original, *copied_file});
}

TEST(virtual_file_system_test, rejects_copy_into_descendant) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto nested = hierarchy.create_directory(source, "nested").value();

    EXPECT_EQ(hierarchy.copy(source, nested), std::unexpected(vfs_error::directory_cycle));
    expect_exact(hierarchy, "src/", {source});
}

TEST_F(physical_file_test, rejects_entire_copy_when_nested_physical_file_disappears) {

    virtual_file_system hierarchy;
    auto source = hierarchy.create_directory(hierarchy.root_id, "src").value();
    auto destination = hierarchy.create_directory(hierarchy.root_id, "backup").value();
    auto nested = hierarchy.create_directory(source, "nested").value();
    auto original = hierarchy.attach_file(nested, "main.cpp", original_file).value();
    ASSERT_TRUE(std::filesystem::remove(original_file));

    EXPECT_EQ(hierarchy.copy(source, destination), std::unexpected(vfs_error::invalid_physical_file));
    EXPECT_EQ(hierarchy.resolve("/backup/src"), std::unexpected(vfs_error::path_not_found));
    expect_exact(hierarchy, "main.cpp", {original});
}
