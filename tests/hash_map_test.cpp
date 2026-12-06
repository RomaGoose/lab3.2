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
