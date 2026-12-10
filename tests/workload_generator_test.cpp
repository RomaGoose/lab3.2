#include <algorithm>
#include <functional>
#include <numeric>
#include <set>
#include <type_traits>

#include "array_sequence.hpp"

#include <gtest/gtest.h>

#include "workload_generator.hpp"

static_assert(std::is_same_v<decltype(generated_workload::entries), array_sequence<generated_entry>>);
static_assert(std::is_same_v<decltype(generated_workload::insertion_inodes), array_sequence<std::size_t>>);
static_assert(std::is_same_v<decltype(generated_workload::exact_queries), array_sequence<std::string>>);
static_assert(std::is_same_v<decltype(generated_workload::prefix_queries), array_sequence<std::string>>);

TEST(workload_generator, creates_requested_number_of_entries) {

    for (std::size_t count : {0, 1, 1000, 10000, 100000}) {
        auto workload = generate_workload({count, 42});
        EXPECT_EQ(workload.entries.size(), count);
    }
}

TEST(workload_generator, parents_form_a_tree_with_nested_entries) {

    auto workload = generate_workload({1000, 42});
    bool has_nested_entry = false;

    for (std::size_t index = 0; index < workload.entries.size(); ++index) {
        auto parent = workload.entries[index].parent_inode;
        if (parent == 0) {
            continue;
        }

        ASSERT_LE(parent, index);
        EXPECT_TRUE(workload.entries[parent - 1].is_directory);
        has_nested_entry = true;
    }

    EXPECT_TRUE(has_nested_entry);
}

TEST(workload_generator, frequent_repeats_reuse_more_names_than_rare_repeats) {

    auto distinct_names = [](name_repetition repetition) {

        auto workload = generate_workload({1000, 42, repetition});
        std::set<std::string> names;
        for (const auto& entry : workload.entries) {
            names.insert(entry.name);
        }

        return names.size();
    };

    auto rare = distinct_names(name_repetition::rare);
    EXPECT_LT(rare, 1000u);
    EXPECT_LT(distinct_names(name_repetition::frequent), rare);
}

TEST(workload_generator, sibling_names_are_unique) {

    for (auto repetition : {name_repetition::rare, name_repetition::frequent}) {
        auto workload = generate_workload({1000, 7, repetition});
        std::set<std::pair<std::size_t, std::string>> siblings;

        for (const auto& entry : workload.entries) {
            ASSERT_TRUE(siblings.emplace(entry.parent_inode, entry.name).second);
        }
    }
}

TEST(workload_generator, order_changes_preserve_tree_and_queries) {

    workload_options options{1000, 42, name_repetition::frequent};
    auto shuffled = generate_workload(options);

    for (auto order : {insertion_order::ascending, insertion_order::descending}) {
        options.order = order;
        auto sorted = generate_workload(options);

        EXPECT_TRUE(std::ranges::equal(sorted.entries, shuffled.entries));
        EXPECT_TRUE(std::ranges::equal(sorted.exact_queries, shuffled.exact_queries));
        EXPECT_TRUE(std::ranges::equal(sorted.prefix_queries, shuffled.prefix_queries));
    }
}

TEST(workload_generator, orders_by_index_key) {

    for (auto order : {insertion_order::ascending, insertion_order::descending, insertion_order::shuffled}) {
        auto workload = generate_workload({1000, 42, name_repetition::frequent, order});

        array_sequence<std::string> keys;
        for (auto inode : workload.insertion_inodes) {
            ASSERT_GE(inode, 1u);
            ASSERT_LE(inode, workload.entries.size());
            const auto& entry = workload.entries[inode - 1];
            keys.append(entry.is_directory ? entry.name + "/" : entry.name);
        }

        EXPECT_EQ(std::ranges::is_sorted(keys), order == insertion_order::ascending);
        EXPECT_EQ(std::ranges::is_sorted(keys, std::greater<>{}), order == insertion_order::descending);
    }
}

TEST(workload_generator, each_order_contains_every_inode_once) {

    for (auto order : {insertion_order::ascending, insertion_order::descending, insertion_order::shuffled}) {
        for (std::size_t count : {0, 1, 1000}) {
            auto workload = generate_workload({count, 42, name_repetition::frequent, order});
            auto& actual = workload.insertion_inodes;
            array_sequence<std::size_t> expected(count);
            std::iota(expected.begin(), expected.end(), std::size_t{1});
            std::sort(actual.begin(), actual.end());

            EXPECT_TRUE(std::ranges::equal(actual, expected));
        }
    }
}

TEST(workload_generator, same_seed_reproduces_tree_order_and_queries) {

    workload_options options{1000, 42};
    auto first = generate_workload(options);
    auto second = generate_workload(options);

    EXPECT_TRUE(std::ranges::equal(first.entries, second.entries));
    EXPECT_TRUE(std::ranges::equal(first.insertion_inodes, second.insertion_inodes));
    EXPECT_TRUE(std::ranges::equal(first.exact_queries, second.exact_queries));
    EXPECT_TRUE(std::ranges::equal(first.prefix_queries, second.prefix_queries));
}

TEST(workload_generator, changing_seed_changes_tree) {

    auto first = generate_workload({1000, 42});
    auto second = generate_workload({1000, 7});

    EXPECT_FALSE(std::ranges::equal(first.entries, second.entries));
}

TEST(workload_generator, query_sample_limit_controls_entry_based_queries) {

    workload_options options{100, 7};
    options.sample_limit = 3;
    auto workload = generate_workload(options);

    EXPECT_EQ(workload.exact_queries.size(), 6u);
    EXPECT_EQ(workload.prefix_queries.size(), 8u);
}

TEST(workload_generator, exact_queries_include_file_and_directory_hits_and_misses) {

    auto workload = generate_workload({1000, 7});
    std::set<std::string> keys;
    for (const auto& entry : workload.entries) {
        keys.insert(entry.is_directory ? entry.name + "/" : entry.name);
    }

    std::set<std::pair<bool, bool>> cases;
    for (const auto& query : workload.exact_queries) {
        cases.emplace(query.ends_with('/'), keys.contains(query));
    }

    EXPECT_EQ(cases.size(), 4u);
}

TEST(workload_generator, prefix_queries_have_misses_and_hits_of_different_selectivity) {

    auto workload = generate_workload({1000, 7});
    std::set<std::size_t> match_counts;

    for (const auto& query : workload.prefix_queries) {
        ASSERT_FALSE(query.empty());
        auto count = std::ranges::count_if(workload.entries, [&](const auto& entry) {
            return entry.index_key().starts_with(query);
        });
        match_counts.insert(count);
    }

    EXPECT_TRUE(match_counts.contains(0));
    EXPECT_GE(match_counts.size(), 3u);
}
