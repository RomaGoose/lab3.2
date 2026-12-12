#include "series.hpp"

#include <algorithm>
#include <charconv>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {

template<class Search>
array_sequence<benchmark_query> prepare_queries(
    const array_sequence<std::string>& keys, const avl_name_index& avl,
    const hash_name_index& hash, Search search) {

    array_sequence<benchmark_query> queries(keys.size());
    for (std::size_t i = 0; i < keys.size(); ++i) {
        auto expected = search(avl, keys[i]);
        std::sort(expected.begin(), expected.end());
        queries[i] = {keys[i], std::move(expected)};
        auto actual = search(hash, keys[i]);
        queries[i].check(actual);
    }

    return queries;
}

benchmark_case prepare(const workload_options& options) {

    auto workload = generate_workload(options);
    benchmark_case data{options, array_sequence<index_entry>(options.entry_count), {}, {}};
    for (std::size_t i = 0; i < options.entry_count; ++i) {
        auto id = workload.insertion_inodes[i];
        data.entries[i] = {workload.entries[id - 1].index_key(), id};
    }

    avl_name_index avl;
    hash_name_index hash;
    populate(avl, data);
    populate(hash, data);
    data.exact_queries = prepare_queries(workload.exact_queries, avl, hash,
        [](const auto& index, const auto& key) { return index.find_exact(key); });
    data.prefix_queries = prepare_queries(workload.prefix_queries, avl, hash,
        [](const auto& index, const auto& key) { return index.find_prefix(key); });

    return data;
}

template<class Number>
Number parse(std::string_view argument) {

    Number value{};
    auto end = argument.data() + argument.size();
    auto result = std::from_chars(argument.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::invalid_argument("expected unsigned integer seed and sizes");
    }

    return value;
}

}

void benchmark_query::check(array_sequence<inode_id>& actual) const {

    std::sort(actual.begin(), actual.end());
    if (expected.size() != actual.size() || !std::equal(actual.begin(), actual.end(), expected.begin())) {
        throw std::runtime_error("index returned different inode IDs for " + key);
    }
}

void benchmark_case::row(std::string_view index, std::string_view operation, int repeat,
                         std::size_t count, std::string_view query, std::size_t matches,
                         std::uint64_t value, std::string_view unit) const {

    auto order = "shuffled";
    if (options.order == insertion_order::ascending) order = "ascending";
    if (options.order == insertion_order::descending) order = "descending";

    std::cout << options.seed << ',' << options.entry_count << ','
              << (options.repetition == name_repetition::rare ? "rare" : "frequent") << ','
              << order << ',' << index << ',' << operation << ',' << repeat << ',' << count
              << ',' << query << ',' << matches << ',' << value << ',' << unit << '\n';
}

int main(int argc, char** argv) {

    try {
        auto seed = argc > 1 ? parse<std::uint64_t>(argv[1]) : 42;
        array_sequence<std::size_t> sizes{1000, 10000, 100000, 1000000};
        if (argc > 2) {
            sizes = array_sequence<std::size_t>(argc - 2);
            for (int i = 2; i < argc; ++i) sizes[i - 2] = parse<std::size_t>(argv[i]);
        }

        std::cout.exceptions(std::ios::badbit | std::ios::failbit);
        std::cout << "seed,size,distribution,order,index,operation,repeat,count,query,matches,value,unit\n";
        for (auto size : sizes) {
            for (auto distribution : {name_repetition::rare, name_repetition::frequent}) {
                for (auto order : {insertion_order::shuffled, insertion_order::ascending,
                                   insertion_order::descending}) {
                    auto data = prepare({size, seed, distribution, order});
                    measure(data);
                }
            }
        }
        std::cout.flush();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }

    return 0;
}
