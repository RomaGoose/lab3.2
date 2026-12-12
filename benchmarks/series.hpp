#pragma once

#include "name_index.hpp"
#include "workload_generator.hpp"

#include <string_view>

struct index_entry {
    std::string key;
    inode_id id;
};

struct benchmark_query {
    std::string key;
    array_sequence<inode_id> expected;

    void check(array_sequence<inode_id>& actual) const;
};

struct benchmark_case {
    workload_options options;
    array_sequence<index_entry> entries;
    array_sequence<benchmark_query> exact_queries;
    array_sequence<benchmark_query> prefix_queries;

    void row(std::string_view index, std::string_view operation, int repeat,
             std::size_t count, std::string_view query, std::size_t matches,
             std::uint64_t value, std::string_view unit) const;
};

void measure(const benchmark_case& data);

template<class Index>
void populate(Index& index, const benchmark_case& data) {

    for (const auto& entry : data.entries) {
        index.add(entry.key, entry.id);
    }
}
