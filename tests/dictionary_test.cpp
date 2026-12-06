#include "dictionary.hpp"

#include "avl_tree.hpp"
#include "hash_map.hpp"

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

using avl_dictionary = avl_map<int, std::string>;
using hash_dictionary = hash_map<int, std::string>;

static_assert(dictionary<avl_dictionary>);
static_assert(dictionary<hash_dictionary>);

class dictionary_without_value_type : public hash_dictionary {
    using hash_dictionary::value_type;
};

struct dictionary_with_mutable_key : hash_dictionary {
    using value_type = std::pair<int, std::string>;
};

static_assert(!dictionary<dictionary_without_value_type>);
static_assert(!dictionary<dictionary_with_mutable_key>);
static_assert(!dictionary<avl_set<int>>);

template<class>
class dictionary_test : public testing::Test {};

using dictionary_types = testing::Types<avl_dictionary, hash_dictionary>;
TYPED_TEST_SUITE(dictionary_test, dictionary_types);

TYPED_TEST(dictionary_test, counts_added_entry) {

    TypeParam map;
    map.add(3, "first");

    EXPECT_EQ(map.size(), 1u);
}

TYPED_TEST(dictionary_test, reads_value_at_key) {

    TypeParam map;
    map.add(3, "file");
    const auto& view = map;

    EXPECT_EQ(view.at(3), "file");
}

TYPED_TEST(dictionary_test, at_returns_mutable_reference) {

    TypeParam map;
    auto& stored = map.try_emplace(3, "first").first;

    map.at(3) = "changed";

    EXPECT_EQ(stored, "changed");
}

TYPED_TEST(dictionary_test, const_at_returns_reference_to_stored_value) {

    TypeParam map;
    const auto& stored = map.try_emplace(3, "first").first;
    const auto& view = map;

    EXPECT_EQ(std::addressof(view.at(3)), std::addressof(stored));
}

TYPED_TEST(dictionary_test, detects_existing_key) {

    TypeParam map;
    map.add(3, "first");

    EXPECT_TRUE(map.contains(3));
}

TYPED_TEST(dictionary_test, detects_missing_key) {

    const TypeParam map;

    EXPECT_FALSE(map.contains(3));
}

TYPED_TEST(dictionary_test, find_returns_mutable_reference) {

    TypeParam map;
    map.add(3, "first");
    auto found = map.find(3);
    ASSERT_TRUE(found);

    found->get() = "changed";

    EXPECT_EQ(map.at(3), "changed");
}

TYPED_TEST(dictionary_test, const_find_returns_const_reference) {

    TypeParam map;
    map.add(3, "first");
    const auto& view = map;
    auto found = view.find(3);
    ASSERT_TRUE(found);

    EXPECT_EQ(&found->get(), &view.at(3));
}

TYPED_TEST(dictionary_test, find_returns_nullopt_for_missing_key) {

    const TypeParam map;

    EXPECT_EQ(map.find(3), std::nullopt);
}

TYPED_TEST(dictionary_test, find_does_not_change_size_on_miss) {

    TypeParam map;
    map.add(3, "first");

    map.find(4);

    EXPECT_EQ(map.size(), 1u);
}

TYPED_TEST(dictionary_test, at_throws_for_missing_key) {

    TypeParam map;

    EXPECT_THROW(map.at(3), std::out_of_range);
}

TYPED_TEST(dictionary_test, at_does_not_change_size_on_miss) {

    TypeParam map;
    map.add(3, "first");
    ASSERT_THROW(map.at(4), std::out_of_range);

    EXPECT_EQ(map.size(), 1u);
}

TYPED_TEST(dictionary_test, const_at_throws_for_missing_key) {

    const TypeParam map;

    EXPECT_THROW(map.at(3), std::out_of_range);
}

TYPED_TEST(dictionary_test, const_at_does_not_change_size_on_miss) {

    TypeParam map;
    map.add(3, "first");
    const auto& view = map;
    ASSERT_THROW(view.at(4), std::out_of_range);

    EXPECT_EQ(view.size(), 1u);
}

TYPED_TEST(dictionary_test, repeated_remove_returns_false) {

    TypeParam map;
    map.add(3, "first");
    map.remove(3);

    EXPECT_FALSE(map.remove(3));
}

TYPED_TEST(dictionary_test, remove_returns_true_for_existing_key) {

    TypeParam map;
    map.add(3, "first");

    EXPECT_TRUE(map.remove(3));
}

TYPED_TEST(dictionary_test, add_returns_true_for_new_key) {

    TypeParam map;
    const int key = 3;
    const std::string value = "first";

    EXPECT_TRUE(map.add(key, value));
}

TYPED_TEST(dictionary_test, add_returns_false_for_duplicate_key) {

    TypeParam map;
    map.add(3, "first");

    EXPECT_FALSE(map.add(3, "second"));
}

TYPED_TEST(dictionary_test, duplicate_add_preserves_value) {

    TypeParam map;
    map.add(3, "first");
    map.add(3, "second");

    EXPECT_EQ(map.at(3), "first");
}

TYPED_TEST(dictionary_test, decrements_count_after_removal) {

    TypeParam map;
    map.add(3, "first");
    map.remove(3);

    EXPECT_EQ(map.size(), 0u);
}

TYPED_TEST(dictionary_test, try_emplace_constructs_value_from_arguments) {

    TypeParam map;
    const int key = 3;
    auto result = map.try_emplace(key, 3, 'x');

    EXPECT_EQ(result.first, "xxx");
}

TYPED_TEST(dictionary_test, try_emplace_returns_true_for_new_key) {

    TypeParam map;
    auto result = map.try_emplace(3, "first");

    EXPECT_TRUE(result.second);
}

TYPED_TEST(dictionary_test, try_emplace_counts_added_entry) {

    TypeParam map;
    map.try_emplace(3, "first");

    EXPECT_EQ(map.size(), 1u);
}

TYPED_TEST(dictionary_test, duplicate_try_emplace_returns_false) {

    TypeParam map;
    map.try_emplace(3, "first");
    auto result = map.try_emplace(3, "second");

    EXPECT_FALSE(result.second);
}

TYPED_TEST(dictionary_test, duplicate_try_emplace_returns_mutable_reference) {

    TypeParam map;
    map.try_emplace(3, "first");
    auto result = map.try_emplace(3, "second");

    result.first = "changed";

    EXPECT_EQ(map.at(3), "changed");
}

struct counted_value {
    explicit counted_value(int& constructions) {

        ++constructions;
    }

    counted_value(const counted_value&) = delete;
    counted_value(counted_value&&) = delete;
};

template<class>
class dictionary_emplace_test : public testing::Test {};

using counted_dictionary_types = testing::Types<
    avl_map<int, counted_value>,
    hash_map<int, counted_value>
>;
TYPED_TEST_SUITE(dictionary_emplace_test, counted_dictionary_types);

TYPED_TEST(dictionary_emplace_test, duplicate_try_emplace_skips_value_construction) {

    int constructions = 0;
    TypeParam map;
    map.try_emplace(3, constructions);

    map.try_emplace(3, constructions);

    EXPECT_EQ(constructions, 1);
}

}
