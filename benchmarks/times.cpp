#include "series.hpp"

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace {

using timer = std::chrono::steady_clock;

auto elapsed(timer::time_point start) {

    return std::chrono::duration_cast<std::chrono::nanoseconds>(timer::now() - start).count();
}

template<class Search>
void time_queries(const benchmark_case& data, std::string_view label, int repeat,
                  std::string_view operation, const array_sequence<benchmark_query>& queries,
                  Search search) {

    for (const auto& query : queries) {
        auto start = timer::now();
        auto ids = search(query.key);
        auto duration = elapsed(start);
        query.check(ids);
        data.row(label, operation, repeat, 1, query.key, ids.size(), duration, "ns");
    }
}

template<class Index>
void time_index(const benchmark_case& data, std::string_view label, int repeat) {

    auto start = timer::now();
    Index index;
    populate(index, data);
    auto duration = elapsed(start);
    data.row(label, "build", repeat, data.entries.size(), "", 0, duration, "ns");

    time_queries(data, label, repeat, "exact", data.exact_queries,
                 [&](const auto& key) { return index.find_exact(key); });
    time_queries(data, label, repeat, "prefix", data.prefix_queries,
                 [&](const auto& key) { return index.find_prefix(key); });

    auto count = std::min<std::size_t>(32, data.entries.size());
    start = timer::now();
    for (std::size_t i = 0; i < count; ++i) {
        const auto& entry = data.entries[i];
        if (!index.remove(entry.key, entry.id)) throw std::runtime_error("missing inode at removal");
    }
    duration = elapsed(start);
    data.row(label, "remove", repeat, count, "", 0, duration, "ns");

    start = timer::now();
    for (std::size_t i = 0; i < count; ++i) {
        const auto& entry = data.entries[i];
        index.add(entry.key, entry.id);
    }
    duration = elapsed(start);
    data.row(label, "insert", repeat, count, "", 0, duration, "ns");
}

}

void measure(const benchmark_case& data) {

    for (int repeat = 1; repeat <= 3; ++repeat) {
        if (repeat % 2 == 1) {
            time_index<avl_name_index>(data, "avl", repeat);
            time_index<hash_name_index>(data, "hash", repeat);
        } else {
            time_index<hash_name_index>(data, "hash", repeat);
            time_index<avl_name_index>(data, "avl", repeat);
        }
    }
}
