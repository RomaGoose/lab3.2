#include "hash_map.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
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

TEST(hash_map_test, distinguishes_colliding_keys) {

    hash_map<int, std::string, colliding_hash> map;
    map.add(1, "first");
    map.add(3, "second");

    EXPECT_EQ(map.at(3), "second");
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

TEST(hash_map_test, doubles_capacity_when_entry_count_reaches_bucket_count) {

    hash_map<int, int> map(3);
    map.add(0, 10);
    map.add(3, 20);
    EXPECT_EQ(map.capacity(), 3u);

    map.add(6, 30);

    EXPECT_EQ(map.capacity(), 6u);
}

TEST(hash_map_test, halves_capacity_at_one_quarter_load) {

    hash_map<int, int> map(4);
    for (int key = 0; key < 4; ++key) {
        map.add(key, key);
    }
    ASSERT_EQ(map.capacity(), 8u);
    map.remove(0);
    EXPECT_EQ(map.capacity(), 8u);

    map.remove(1);

    EXPECT_EQ(map.capacity(), 4u);
}

TEST(hash_map_test, try_emplace_returns_live_reference_when_growing) {

    hash_map<int, std::unique_ptr<int>> map(1);

    auto [value, inserted] = map.try_emplace(7, std::make_unique<int>(21));
    ASSERT_TRUE(inserted);
    ASSERT_EQ(map.capacity(), 2u);

    EXPECT_EQ(&value, &map.at(7));
}

TEST(hash_map_test, duplicate_at_growth_threshold_keeps_capacity) {

    hash_map<int, int> map(2);
    map.add(1, 10);

    map.try_emplace(1, 20);

    EXPECT_EQ(map.capacity(), 2u);
}

TEST(hash_map_test, returns_to_initial_capacity_after_multiple_resize_cycles) {

    hash_map<int, int> map(3);
    for (int cycle = 0; cycle < 3; ++cycle) {
        for (int key = 0; key < 12; ++key) {
            map.add(key, cycle);
        }
        EXPECT_EQ(map.capacity(), 24u);

        for (int key = 0; key < 12; ++key) {
            map.remove(key);
        }
        EXPECT_EQ(map.capacity(), 3u);
    }
}

TEST(hash_map_test, preserves_entries_and_size_after_growing) {

    hash_map<int, std::unique_ptr<int>> map(3);
    map.add(3, std::make_unique<int>(10));
    map.add(9, std::make_unique<int>(20));
    map.add(6, std::make_unique<int>(30));
    ASSERT_EQ(map.capacity(), 6u);

    EXPECT_EQ(map.size(), 3u);
    EXPECT_EQ(*map.at(3), 10);
    EXPECT_EQ(*map.at(9), 20);
    EXPECT_EQ(*map.at(6), 30);
}

TEST(hash_map_test, preserves_surviving_entries_and_size_after_shrinking) {

    hash_map<int, int> map(4);
    map.add(4, 10);
    map.add(12, 20);
    map.add(20, 30);
    map.add(28, 40);

    map.remove(12);
    map.remove(20);
    ASSERT_EQ(map.capacity(), 4u);

    EXPECT_EQ(map.size(), 2u);
    EXPECT_EQ(map.at(4), 10);
    EXPECT_EQ(map.at(28), 40);
    EXPECT_FALSE(map.contains(12));
    EXPECT_FALSE(map.contains(20));
}

TEST(hash_map_test, failed_growth_preserves_previous_entries) {

    int rejected_key = 0;
    auto hash = [&rejected_key](int key) -> std::size_t {
        if (key == rejected_key) throw std::runtime_error("hash failed");

        return key;
    };
    hash_map<int, int, decltype(hash)> map(3, hash);
    map.add(1, 10);
    map.add(2, 20);
    rejected_key = 2;

    EXPECT_THROW(map.add(3, 30), std::runtime_error);
    rejected_key = 0;

    EXPECT_EQ(map.capacity(), 3u);
    EXPECT_EQ(map.size(), 2u);
    EXPECT_EQ(map.at(1), 10);
    EXPECT_EQ(map.at(2), 20);
    EXPECT_FALSE(map.contains(3));
}

TEST(hash_map_test, failed_shrink_preserves_the_entry_to_remove) {

    int rejected_key = 0;
    auto hash = [&rejected_key](int key) -> std::size_t {
        if (key == rejected_key) throw std::runtime_error("hash failed");

        return key;
    };
    hash_map<int, int, decltype(hash)> map(2, hash);
    map.add(1, 10);
    map.add(2, 20);
    rejected_key = 1;

    EXPECT_THROW(map.remove(2), std::runtime_error);
    rejected_key = 0;

    EXPECT_EQ(map.capacity(), 4u);
    EXPECT_EQ(map.size(), 2u);
    EXPECT_EQ(map.at(1), 10);
    EXPECT_EQ(map.at(2), 20);
}

TEST(hash_map_test, resize_preserves_address_of_immovable_value) {

    struct immovable_value {
        immovable_value() = default;
        immovable_value(const immovable_value&) = delete;
        immovable_value(immovable_value&&) = delete;
    };

    hash_map<int, immovable_value> map(2);
    auto [original, inserted] = map.try_emplace(1);
    ASSERT_TRUE(inserted);

    map.try_emplace(3);
    ASSERT_EQ(map.capacity(), 4u);
    EXPECT_EQ(&map.at(1), &original);

    map.remove(3);
    ASSERT_EQ(map.capacity(), 2u);
    EXPECT_EQ(&map.at(1), &original);
}
