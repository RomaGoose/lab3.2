#include "workload_generator.hpp"

#include <algorithm>
#include <numeric>
#include <random>
#include <utility>

namespace {

struct generated_directory {
    std::size_t inode;
    std::size_t child_count;
};

array_sequence<generated_entry> generate_entries(
    const workload_options& options, std::mt19937_64& random) {

    array_sequence<generated_entry> entries(options.entry_count);
    array_sequence<generated_directory> directories{{0, 0}};

    int shared_slots = options.repetition == name_repetition::rare ? 1 : 12;
    std::uniform_int_distribution<int> name_slot(0, 15);

    for (std::size_t index = 0; index < options.entry_count; ++index) {
        std::uniform_int_distribution<std::size_t> pick_parent(0, directories.size() - 1);
        auto& parent = directories[pick_parent(random)];
        ++parent.child_count;

        auto inode = index + 1;
        bool is_directory = index % 4 == 0;
        std::string name = is_directory ? "dir-" : "file-";
        if (name_slot(random) < shared_slots) {
            name += "shared-" + std::to_string(parent.child_count);
        } else {
            name += std::to_string(inode);
        }

        entries[index] = {parent.inode, std::move(name), is_directory};
        if (is_directory) {
            directories.append(generated_directory{inode, 0});
        }
    }

    return entries;
}

void generate_queries(
    generated_workload& workload, std::size_t sample_limit, std::mt19937_64& random) {

    workload.prefix_queries = {"dir-", "file-"};
    auto count = workload.entries.size();
    if (count == 0) {
        workload.exact_queries = {"missing", "missing/"};
        return;
    }

    std::uniform_int_distribution<std::size_t> pick_entry(0, count - 1);
    for (std::size_t i = 0; i < std::min(count, sample_limit); ++i) {
        auto index = i < 2 || count <= sample_limit ? i : pick_entry(random);
        const auto& entry = workload.entries[index];
        auto missing_name = entry.name + "-missing";

        workload.exact_queries.append(entry.index_key());
        workload.exact_queries.append(entry.is_directory ? missing_name + "/" : missing_name);
        workload.prefix_queries.append(entry.name);
        workload.prefix_queries.append(missing_name);
    }
}

array_sequence<std::size_t> order_inodes(
    const array_sequence<generated_entry>& entries, insertion_order order, std::mt19937_64& random) {

    array_sequence<std::size_t> inode_ids(entries.size());
    std::iota(inode_ids.begin(), inode_ids.end(), std::size_t{1});

    if (order == insertion_order::shuffled) {
        std::shuffle(inode_ids.begin(), inode_ids.end(), random);
        return inode_ids;
    }

    array_sequence<std::string> keys(entries.size());
    std::transform(entries.begin(), entries.end(), keys.begin(), [](const generated_entry& entry) {

        return entry.index_key();
    });

    std::stable_sort(inode_ids.begin(), inode_ids.end(), [&](std::size_t left, std::size_t right) {
        if (order == insertion_order::descending) {
            return keys[right - 1] < keys[left - 1];
        }

        return keys[left - 1] < keys[right - 1];
    });

    return inode_ids;
}

}

std::string generated_entry::index_key() const {

    return is_directory ? name + "/" : name;
}

generated_workload generate_workload(const workload_options& options) {

    std::mt19937_64 random(options.seed);
    generated_workload result;
    result.entries = generate_entries(options, random);
    generate_queries(result, options.sample_limit, random);
    result.insertion_inodes = order_inodes(result.entries, options.order, random);

    return result;
}
