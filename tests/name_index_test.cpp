#include "name_index.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <initializer_list>

namespace {

template<class>
class name_index_test : public testing::Test {
    protected:
        static void expect_inodes(
            const array_sequence<inode_id>& actual, std::initializer_list<inode_id> expected
        ) {

            ASSERT_EQ(actual.size(), expected.size());
            for (std::size_t position = 0; position < expected.size(); ++position) {
                EXPECT_EQ(actual[position], expected.begin()[position]);
            }
        }
};

using index_types = testing::Types<avl_name_index, hash_name_index>;
TYPED_TEST_SUITE(name_index_test, index_types);

TYPED_TEST(name_index_test, finds_inode_by_exact_name) {

    TypeParam index;
    index.add("name", 3);

    this->expect_inodes(index.find_exact("name"), {3});
}

TYPED_TEST(name_index_test, exact_search_distinguishes_file_and_directory) {

    TypeParam index;
    index.add("name", 3);
    index.add("name/", 4);

    this->expect_inodes(index.find_exact("name/"), {4});
}

TYPED_TEST(name_index_test, exact_search_returns_all_inodes_for_a_name) {

    TypeParam index;
    index.add("name", 3);
    index.add("name", 4);
    index.add("name", 5);

    this->expect_inodes(index.find_exact("name"), {3, 4, 5});
}

TYPED_TEST(name_index_test, exact_search_returns_empty_result_for_missing_name) {

    TypeParam index;
    index.add("name/", 4);

    this->expect_inodes(index.find_exact("name"), {});
}

TYPED_TEST(name_index_test, removes_only_the_requested_inode) {

    TypeParam index;
    index.add("name", 3);
    index.add("name", 4);
    index.add("name", 5);

    index.remove("name", 4);

    this->expect_inodes(index.find_exact("name"), {3, 5});
}

TYPED_TEST(name_index_test, removes_the_last_inode_for_a_name) {

    TypeParam index;
    index.add("name", 3);

    index.remove("name", 3);

    this->expect_inodes(index.find_exact("name"), {});
}

TYPED_TEST(name_index_test, reports_missing_inode_on_removal) {

    TypeParam index;
    index.add("name", 3);

    EXPECT_FALSE(index.remove("name", 4));
}

TYPED_TEST(name_index_test, prefix_search_collects_all_inodes_in_the_matching_range) {

    TypeParam index;
    index.add("namd", 1);
    index.add("name", 2);
    index.add("name/", 3);
    index.add("name/", 4);
    index.add("namesake", 5);
    index.add("namf", 6);

    auto matches = index.find_prefix("name");
    std::sort(matches.begin(), matches.end());

    this->expect_inodes(matches, {2, 3, 4, 5});
}

TYPED_TEST(name_index_test, prefix_search_includes_a_match_at_the_end) {

    TypeParam index;
    index.add("name", 3);
    index.add("name/", 4);

    this->expect_inodes(index.find_prefix("name/"), {4});
}

TYPED_TEST(name_index_test, prefix_search_returns_empty_result_without_matches) {

    TypeParam index;
    index.add("namd", 3);
    index.add("namf", 4);

    this->expect_inodes(index.find_prefix("name"), {});
}

}
