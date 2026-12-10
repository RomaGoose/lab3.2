#pragma once

#include "array_sequence.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

enum class name_repetition { rare, frequent };

enum class insertion_order { shuffled, ascending, descending };

struct workload_options {
    std::size_t entry_count;
    std::uint64_t seed;
    name_repetition repetition = name_repetition::rare;
    insertion_order order = insertion_order::shuffled;
    std::size_t sample_limit = 32;
};

struct generated_entry {
    std::size_t parent_inode;
    std::string name;
    bool is_directory;

    std::string index_key() const;
    bool operator==(const generated_entry&) const = default;
};

struct generated_workload {
    array_sequence<generated_entry> entries;
    array_sequence<std::size_t> insertion_inodes;
    array_sequence<std::string> exact_queries;
    array_sequence<std::string> prefix_queries;
};

generated_workload generate_workload(const workload_options& options);
