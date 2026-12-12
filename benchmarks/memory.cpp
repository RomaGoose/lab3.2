#include "series.hpp"

#include <cstdlib>
#include <limits>
#include <new>

namespace {

struct alignas(std::max_align_t) allocation_header {
    std::size_t size;
};

struct memory_usage {
    std::size_t calls;
    std::size_t live_bytes;
};

memory_usage usage{};

template<class Index>
void measure_build(const benchmark_case& data, std::string_view label) {

    auto before = usage;
    Index index;
    populate(index, data);
    auto after = usage;
    data.row(label, "build", 1, data.entries.size(), "", 0, after.calls - before.calls, "allocations");
    data.row(label, "build", 1, data.entries.size(), "", 0, after.live_bytes - before.live_bytes, "bytes");
}

}

void* operator new(std::size_t size) {

    if (size > std::numeric_limits<std::size_t>::max() - sizeof(allocation_header)) throw std::bad_alloc();
    auto storage = std::malloc(sizeof(allocation_header) + size);
    if (!storage) throw std::bad_alloc();

    auto header = new (storage) allocation_header{size};
    ++usage.calls;
    usage.live_bytes += size;

    return header + 1;
}

void operator delete(void* pointer) noexcept {
    if (!pointer) return;

    auto header = static_cast<allocation_header*>(pointer) - 1;
    usage.live_bytes -= header->size;
    std::free(header);
}

void operator delete(void* pointer, std::size_t) noexcept {

    ::operator delete(pointer);
}

void* operator new[](std::size_t size) {

    return ::operator new(size);
}

void operator delete[](void* pointer) noexcept {

    ::operator delete(pointer);
}

void operator delete[](void* pointer, std::size_t) noexcept {

    ::operator delete(pointer);
}

void measure(const benchmark_case& data) {

    measure_build<avl_name_index>(data, "avl");
    measure_build<hash_name_index>(data, "hash");
}
