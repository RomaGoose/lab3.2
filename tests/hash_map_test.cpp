#include "hash_map.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace {

struct colliding_hash {
    std::size_t operator()(int key) const {
        return static_cast<std::size_t>(key) % 2;
    }
};

}

TEST(hash_map_test, starts_with_requested_capacity) {

    const hash_map<int, int> map(3);

    EXPECT_EQ(map.capacity(), 3u);
}

TEST(hash_map_test, counts_added_entry) {

    hash_map<int, int> map;
    map.add(3, 15);

    EXPECT_EQ(map.size(), 1u);
}

TEST(hash_map_test, reads_value_at_key) {

    hash_map<std::string, int> map;
    map.add("file", 15);
    const auto& view = map;

    static_assert(std::is_same_v<decltype(view.at("file")), const int&>);
    EXPECT_EQ(view.at("file"), 15);
}

TEST(hash_map_test, at_returns_mutable_reference) {

    hash_map<int, int> map;
    map.add(3, 15);

    static_assert(std::is_same_v<decltype(map.at(3)), int&>);
    map.at(3) = 42;

    EXPECT_EQ(map.at(3), 42);
}

TEST(hash_map_test, detects_existing_key) {

    hash_map<int, int> map;
    map.add(3, 15);

    EXPECT_TRUE(map.contains(3));
}

TEST(hash_map_test, removes_key_from_collision_chain) {

    hash_map<int, int, colliding_hash> map;
    map.add(1, 10);
    map.add(3, 20);
    map.add(5, 30);

    map.remove(3);

    std::vector<int> keys;
    map.for_each([&](int key, int) {

        keys.push_back(key);
    });
    std::sort(keys.begin(), keys.end());

    EXPECT_EQ(keys, (std::vector<int>{1, 5}));
}

TEST(hash_map_test, visits_all_entries_including_collisions) {

    hash_map<int, std::string, colliding_hash> map(4);
    map.add(0, "root");
    map.add(4, "file");
    map.add(1, "other");

    std::vector<std::pair<int, std::string>> entries;
    const auto& view = map;
    view.for_each([&](const int& key, const std::string& value) {

        entries.emplace_back(key, value);
    });
    std::sort(entries.begin(), entries.end());

    const std::vector<std::pair<int, std::string>> expected{
        {0, "root"}, {1, "other"}, {4, "file"}
    };
    EXPECT_EQ(entries, expected);
}

TEST(hash_map_test, rejects_zero_capacity) {

    using map_type = hash_map<int, int>;

    EXPECT_THROW(map_type(0), std::invalid_argument);
}

TEST(hash_map_test, detects_missing_key) {

    const hash_map<int, int> map;

    EXPECT_FALSE(map.contains(3));
}

TEST(hash_map_test, find_returns_mutable_reference) {

    hash_map<int, int> map;
    map.add(3, 15);
    auto found = map.find(3);
    ASSERT_TRUE(found);

    static_assert(std::is_same_v<decltype(found), std::optional<std::reference_wrapper<int>>>);
    found->get() = 42;

    EXPECT_EQ(map.at(3), 42);
}

TEST(hash_map_test, const_find_returns_const_reference) {

    hash_map<int, int> map;
    map.add(3, 15);
    const auto& view = map;
    auto found = view.find(3);
    ASSERT_TRUE(found);

    static_assert(
        std::is_same_v<decltype(found), std::optional<std::reference_wrapper<const int>>>
    );
    EXPECT_EQ(&found->get(), &view.at(3));
}

TEST(hash_map_test, find_returns_nullopt_for_missing_key) {

    const hash_map<int, int> map;

    EXPECT_EQ(map.find(3), std::nullopt);
}

TEST(hash_map_test, find_does_not_change_size_on_miss) {

    hash_map<int, int> map;
    map.add(3, 15);

    map.find(4);

    EXPECT_EQ(map.size(), 1u);
}

TEST(hash_map_test, at_throws_for_missing_key) {

    const hash_map<int, int> map;

    EXPECT_THROW(map.at(3), std::out_of_range);
}

TEST(hash_map_test, remove_returns_false_for_missing_key) {

    hash_map<int, int> map;

    EXPECT_FALSE(map.remove(3));
}

TEST(hash_map_test, remove_returns_true_for_existing_key) {

    hash_map<int, int> map;
    map.add(3, 15);

    EXPECT_TRUE(map.remove(3));
}

TEST(hash_map_test, add_returns_true_for_new_key) {

    hash_map<int, int> map;

    EXPECT_TRUE(map.add(3, 15));
}

TEST(hash_map_test, add_returns_false_for_duplicate_key) {

    hash_map<int, int> map;
    map.add(3, 15);

    EXPECT_FALSE(map.add(3, 21));
}

TEST(hash_map_test, duplicate_add_preserves_value) {

    hash_map<int, int> map;
    map.add(3, 15);
    map.add(3, 21);

    EXPECT_EQ(map.at(3), 15);
}

TEST(hash_map_test, decrements_count_after_removal) {

    hash_map<int, int> map;
    map.add(3, 15);
    map.remove(3);

    EXPECT_EQ(map.size(), 0u);
}

TEST(hash_map_test, distinguishes_colliding_keys) {

    hash_map<int, std::string, colliding_hash> map;
    map.add(1, "first");
    map.add(3, "second");

    EXPECT_EQ(map.at(3), "second");
}

TEST(hash_map_test, try_emplace_constructs_value_from_arguments) {

    hash_map<int, std::string> map;
    const int key = 3;
    auto [value, inserted] = map.try_emplace(key, 3, 'x');
    ASSERT_TRUE(inserted);

    EXPECT_EQ(value, "xxx");
}

TEST(hash_map_test, duplicate_try_emplace_skips_value_construction) {

    struct counted_value {
        explicit counted_value(int& constructions) {

            ++constructions;
        }

        counted_value(const counted_value&) = delete;
    };

    int constructions = 0;
    hash_map<int, counted_value> map;
    map.try_emplace(3, constructions);
    const auto duplicate = map.try_emplace(3, constructions);
    ASSERT_FALSE(duplicate.second);

    EXPECT_EQ(constructions, 1);
}

TEST(hash_map_test, duplicate_try_emplace_returns_mutable_reference) {

    hash_map<int, int> map;
    map.try_emplace(3, 15);
    auto [value, inserted] = map.try_emplace(3, 21);
    ASSERT_FALSE(inserted);

    value = 42;

    EXPECT_EQ(map.at(3), 42);
}

TEST(hash_map_test, retrieves_move_only_value_from_collision_chain) {

    hash_map<int, std::unique_ptr<int>, colliding_hash> map;
    map.add(1, std::make_unique<int>(10));
    map.try_emplace(3, std::make_unique<int>(30));
    const auto& value = map.at(3);
    ASSERT_TRUE(value);

    EXPECT_EQ(*value, 30);
}

TEST(hash_map_test, remains_usable_after_being_moved_from) {

    hash_map<int, std::unique_ptr<int>> map;
    map.add(3, std::make_unique<int>(15));
    auto moved = std::move(map);

    map.add(9, std::make_unique<int>(21));

    EXPECT_EQ(map.size(), 1u);
}

TEST(hash_map_test, move_transfers_move_only_value) {

    hash_map<int, std::unique_ptr<int>> map(3);
    map.add(2, std::make_unique<int>(15));

    const auto moved = std::move(map);

    EXPECT_EQ(*moved.at(2), 15);
}

TEST(hash_map_test, copies_entries_independently) {

    hash_map<int, std::string, colliding_hash> map(3);
    map.add(1, "first");
    map.add(3, "second");
    const auto copy = map;

    map.at(3) = "changed";

    EXPECT_EQ(copy.at(3), "second");
}
