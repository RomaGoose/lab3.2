
#pragma once

#include "array_sequence.hpp"
#include "list_sequence.hpp"

#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace hash_map_detail {

template<class... Types>
concept copy_constructible = (std::is_copy_constructible_v<Types> && ...);

template<class... Types>
concept nothrow_swappable = (std::is_nothrow_swappable_v<Types> && ...);

template<class Visitor, class Key, class Value>
concept entry_visitor = std::is_invocable_v<Visitor&, const Key&, const Value&>;

}

template<class Key, class Value, class Hash = std::hash<Key>,
         class KeyEqual = std::equal_to<Key>>
class hash_map {
    private:
        struct entry {
            const Key key;
            Value value;

            template<class K, class... Args>
            entry(K&& key, Args&&... args);
        };

        using bucket = list_sequence<entry>;

        Hash hash;
        KeyEqual key_equal;
        array_sequence<bucket> buckets;
        std::size_t minimum_capacity;
        std::size_t entry_count = 0;

    public:
        using key_type = Key;
        using mapped_type = Value;
        using value_type = std::pair<const Key, Value>;

        explicit hash_map(std::size_t capacity = 8, Hash hash = Hash{}, KeyEqual key_equal = KeyEqual{});

        hash_map(const hash_map& other)
            requires hash_map_detail::copy_constructible<Hash, KeyEqual, entry>;
        hash_map(hash_map&& other)
            requires hash_map_detail::copy_constructible<Hash, KeyEqual>;
        hash_map& operator=(hash_map other) noexcept
            requires hash_map_detail::nothrow_swappable<Hash, KeyEqual>;

        std::size_t size() const noexcept;
        std::size_t capacity() const noexcept;

        bool contains(const Key& key) const;
        std::optional<std::reference_wrapper<Value>> find(const Key& key);
        std::optional<std::reference_wrapper<const Value>> find(const Key& key) const;
        Value& at(const Key& key);
        const Value& at(const Key& key) const;

        template<class K, class V>
        bool add(K&& key, V&& value);

        template<class... Args>
        std::pair<Value&, bool> try_emplace(const Key& key, Args&&... args);

        template<class... Args>
        std::pair<Value&, bool> try_emplace(Key&& key, Args&&... args);

        bool remove(const Key& key);

        template<class Visitor>
            requires hash_map_detail::entry_visitor<Visitor, Key, Value>
        void for_each(Visitor&& visitor) const;

    private:
        std::size_t hash_key(const Key& key) const;
        std::size_t bucket_index(const Key& key) const;
        array_sequence<std::size_t> find_destinations(
            std::size_t new_capacity, const entry* excluded = nullptr
        ) const;
        void redistribute_into(
            array_sequence<bucket>& replacement, const array_sequence<std::size_t>& destinations
        );

        template<class Bucket>
        auto find_entry(Bucket& chain, const Key& key) const;

        template<class Bucket>
        auto find_value(Bucket& chain, const Key& key) const;

        template<class K, class... Args>
        std::pair<Value&, bool> emplace_entry(K&& key, Args&&... args);
};

template<class Key, class Value, class Hash, class KeyEqual>
template<class K, class... Args>
hash_map<Key, Value, Hash, KeyEqual>::entry::entry(K&& key, Args&&... args)
    : key(std::forward<K>(key)), value(std::forward<Args>(args)...) {}

template<class Key, class Value, class Hash, class KeyEqual>
hash_map<Key, Value, Hash, KeyEqual>::hash_map(
    std::size_t capacity, Hash hash, KeyEqual key_equal
) : hash(std::move(hash)), key_equal(std::move(key_equal)), buckets(capacity),
    minimum_capacity(capacity) {
    if (capacity == 0) throw std::invalid_argument("hash_map capacity must be positive");
}

template<class Key, class Value, class Hash, class KeyEqual>
hash_map<Key, Value, Hash, KeyEqual>::hash_map(const hash_map& other)
    requires hash_map_detail::copy_constructible<Hash, KeyEqual, entry>
    : hash(other.hash), key_equal(other.key_equal), buckets(other.capacity()),
      minimum_capacity(other.minimum_capacity), entry_count(other.entry_count) {

    for (std::size_t index = 0; index < capacity(); ++index) {
        for (const auto& [key, value] : other.buckets[index]) {
            buckets[index].emplace_back(key, value);
        }
    }
}

template<class Key, class Value, class Hash, class KeyEqual>
hash_map<Key, Value, Hash, KeyEqual>::hash_map(hash_map&& other)
    requires hash_map_detail::copy_constructible<Hash, KeyEqual>
    : hash(other.hash), key_equal(other.key_equal), buckets(other.minimum_capacity),
      minimum_capacity(other.minimum_capacity) {

    buckets.swap(other.buckets);
    entry_count = std::exchange(other.entry_count, 0);
}

template<class Key, class Value, class Hash, class KeyEqual>
hash_map<Key, Value, Hash, KeyEqual>&
hash_map<Key, Value, Hash, KeyEqual>::operator=(hash_map other) noexcept
    requires hash_map_detail::nothrow_swappable<Hash, KeyEqual> {

    using std::swap;
    swap(hash, other.hash);
    swap(key_equal, other.key_equal);
    buckets.swap(other.buckets);
    swap(minimum_capacity, other.minimum_capacity);
    swap(entry_count, other.entry_count);

    return *this;
}

template<class Key, class Value, class Hash, class KeyEqual>
std::size_t hash_map<Key, Value, Hash, KeyEqual>::size() const noexcept {

    return entry_count;
}

template<class Key, class Value, class Hash, class KeyEqual>
std::size_t hash_map<Key, Value, Hash, KeyEqual>::capacity() const noexcept {

    return buckets.size();
}

template<class Key, class Value, class Hash, class KeyEqual>
bool hash_map<Key, Value, Hash, KeyEqual>::contains(const Key& key) const {

    return find(key).has_value();
}

template<class Key, class Value, class Hash, class KeyEqual>
std::optional<std::reference_wrapper<Value>>
hash_map<Key, Value, Hash, KeyEqual>::find(const Key& key) {

    return find_value(buckets[bucket_index(key)], key);
}

template<class Key, class Value, class Hash, class KeyEqual>
std::optional<std::reference_wrapper<const Value>>
hash_map<Key, Value, Hash, KeyEqual>::find(const Key& key) const {

    return find_value(buckets[bucket_index(key)], key);
}

template<class Key, class Value, class Hash, class KeyEqual>
Value& hash_map<Key, Value, Hash, KeyEqual>::at(const Key& key) {

    auto found = find(key);
    if (found) return found->get();

    throw std::out_of_range("hash_map key not found");
}

template<class Key, class Value, class Hash, class KeyEqual>
const Value& hash_map<Key, Value, Hash, KeyEqual>::at(const Key& key) const {

    auto found = find(key);
    if (found) return found->get();

    throw std::out_of_range("hash_map key not found");
}

template<class Key, class Value, class Hash, class KeyEqual>
template<class K, class V>
bool hash_map<Key, Value, Hash, KeyEqual>::add(K&& key, V&& value) {

    return try_emplace(std::forward<K>(key), std::forward<V>(value)).second;
}

template<class Key, class Value, class Hash, class KeyEqual>
template<class... Args>
std::pair<Value&, bool> hash_map<Key, Value, Hash, KeyEqual>::try_emplace(
    const Key& key, Args&&... args
) {

    return emplace_entry(key, std::forward<Args>(args)...);
}

template<class Key, class Value, class Hash, class KeyEqual>
template<class... Args>
std::pair<Value&, bool> hash_map<Key, Value, Hash, KeyEqual>::try_emplace(
    Key&& key, Args&&... args
) {

    return emplace_entry(std::move(key), std::forward<Args>(args)...);
}

template<class Key, class Value, class Hash, class KeyEqual>
template<class K, class... Args>
std::pair<Value&, bool> hash_map<Key, Value, Hash, KeyEqual>::emplace_entry(
    K&& key, Args&&... args
) {

    std::size_t key_hash = hash_key(key);
    auto& chain = buckets[key_hash % capacity()];
    auto found = find_entry(chain, key);
    if (found != chain.end()) return {(*found).value, false};

    if (entry_count < capacity() - 1) {
        auto& added = chain.emplace_back(std::forward<K>(key), std::forward<Args>(args)...);
        ++entry_count;

        return {added.value, true};
    }

    if (capacity() > std::numeric_limits<std::size_t>::max() / 2) {
        throw std::length_error("hash_map capacity cannot be doubled");
    }

    array_sequence<bucket> replacement(capacity() * 2);
    auto& added = replacement[key_hash % replacement.size()].emplace_back(
        std::forward<K>(key), std::forward<Args>(args)...
    );
    redistribute_into(replacement, find_destinations(replacement.size()));
    buckets.swap(replacement);
    ++entry_count;

    return {added.value, true};
}

template<class Key, class Value, class Hash, class KeyEqual>
template<class Bucket>
auto hash_map<Key, Value, Hash, KeyEqual>::find_entry(Bucket& chain, const Key& key) const {

    auto position = chain.begin();
    auto end = chain.end();
    while (position != end && !key_equal((*position).key, key)) {
        ++position;
    }

    return position;
}

template<class Key, class Value, class Hash, class KeyEqual>
bool hash_map<Key, Value, Hash, KeyEqual>::remove(const Key& key) {

    auto& chain = buckets[bucket_index(key)];
    auto found = find_entry(chain, key);
    if (found == chain.end()) return false;

    if (capacity() > minimum_capacity && entry_count - 1 <= capacity() / 4) {
        array_sequence<bucket> replacement(capacity() / 2);
        auto destinations = find_destinations(replacement.size(), &*found);

        chain.remove(found);
        redistribute_into(replacement, destinations);
        buckets.swap(replacement);
    } else {
        chain.remove(found);
    }
    --entry_count;

    return true;
}

template<class Key, class Value, class Hash, class KeyEqual>
template<class Visitor>
    requires hash_map_detail::entry_visitor<Visitor, Key, Value>
void hash_map<Key, Value, Hash, KeyEqual>::for_each(Visitor&& visitor) const {

    for (const auto& chain : buckets) {
        for (const auto& [key, value] : chain) {
            std::invoke(visitor, key, value);
        }
    }
}

template<class Key, class Value, class Hash, class KeyEqual>
std::size_t hash_map<Key, Value, Hash, KeyEqual>::hash_key(const Key& key) const {

    return hash(key);
}

template<class Key, class Value, class Hash, class KeyEqual>
std::size_t hash_map<Key, Value, Hash, KeyEqual>::bucket_index(const Key& key) const {

    return hash_key(key) % capacity();
}

template<class Key, class Value, class Hash, class KeyEqual>
template<class Bucket>
auto hash_map<Key, Value, Hash, KeyEqual>::find_value(Bucket& chain, const Key& key) const {

    auto found = find_entry(chain, key);

    return found == chain.end() ? std::nullopt : std::optional{std::ref((*found).value)};
}

template<class Key, class Value, class Hash, class KeyEqual>
array_sequence<std::size_t> hash_map<Key, Value, Hash, KeyEqual>::find_destinations(
    std::size_t new_capacity, const entry* excluded
) const {

    array_sequence<std::size_t> destinations(entry_count - (excluded != nullptr));
    std::size_t next_destination = 0;
    for (const auto& chain : buckets) {
        for (const auto& item : chain) {
            if (&item == excluded) continue;

            destinations[next_destination++] = hash_key(item.key) % new_capacity;
        }
    }

    return destinations;
}

template<class Key, class Value, class Hash, class KeyEqual>
void hash_map<Key, Value, Hash, KeyEqual>::redistribute_into(
    array_sequence<bucket>& replacement, const array_sequence<std::size_t>& destinations
) {

    std::size_t next_destination = 0;
    for (auto& chain : buckets) {
        auto position = chain.begin();
        while (position != chain.end()) {
            auto current = position++;
            auto& target = replacement[destinations[next_destination++]];
            target.splice(target.end(), chain, current);
        }
    }
}
