#pragma once

#include "array_sequence.hpp"
#include "avl_tree.hpp"
#include "dictionary.hpp"
#include "hash_map.hpp"

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>

using inode_id = std::size_t;

namespace name_index_detail {

template<class D>
concept has_capacity = requires(const D& map) {
    map.capacity();
};

struct indexed_inode {
    inode_id id = 0;
};

using indexed_inodes = array_sequence<indexed_inode>;

}

template<dictionary D>
class name_index {
    private:
        using indexed_inodes = name_index_detail::indexed_inodes;

        D entries;

    public:
        void add(const std::string& key, inode_id id);
        bool remove(const std::string& key, inode_id id);

        std::size_t capacity() const requires name_index_detail::has_capacity<D>;

        array_sequence<inode_id> find_exact(const std::string& key) const;
        array_sequence<inode_id> find_prefix(const std::string& prefix) const;

    private:
        static void copy_ids(
            const indexed_inodes& inodes, array_sequence<inode_id>& result, std::size_t offset
        );
};

using avl_name_index = name_index<avl_map<std::string, name_index_detail::indexed_inodes>>;
using hash_name_index = name_index<hash_map<std::string, name_index_detail::indexed_inodes>>;

template<dictionary D>
void name_index<D>::add(const std::string& key, inode_id id) {

    name_index_detail::indexed_inode inode{id};
    auto [inodes, inserted] = entries.try_emplace(key, std::initializer_list{inode});
    if (!inserted) {
        inodes.append(inode);
    }
}

template<dictionary D>
bool name_index<D>::remove(const std::string& key, inode_id id) {

    auto found = entries.find(key);
    if (!found) return false;

    auto& inodes = found->get();
    for (std::size_t position = 0; position < inodes.size(); ++position) {
        if (inodes[position].id == id) {
            if (inodes.size() == 1) return entries.remove(key);

            inodes.remove_at(position);

            return true;
        }
    }

    return false;
}

template<dictionary D>
std::size_t name_index<D>::capacity() const requires name_index_detail::has_capacity<D> {

    return entries.capacity();
}

template<dictionary D>
array_sequence<inode_id> name_index<D>::find_exact(const std::string& key) const {

    auto found = entries.find(key);
    if (!found) return array_sequence<inode_id>(0);

    const auto& inodes = found->get();
    array_sequence<inode_id> result(inodes.size());
    copy_ids(inodes, result, 0);

    return result;
}

template<dictionary D>
array_sequence<inode_id> name_index<D>::find_prefix(const std::string& prefix) const {

    array_sequence<std::optional<std::reference_wrapper<const indexed_inodes>>> matches;
    std::size_t count = 0;
    auto collect = [&matches, &count, &prefix](const std::string& key, const indexed_inodes& inodes) {
        if (!key.starts_with(prefix)) return false;

        matches.append(std::cref(inodes));
        count += inodes.size();

        return true;
    };

    if constexpr (requires { entries.traverse_from(prefix, collect); }) {
        entries.traverse_from(prefix, collect);
    } else {
        entries.for_each(collect);
    }

    array_sequence<inode_id> result(count);
    std::size_t offset = 0;
    for (const auto& match : matches) {
        const auto& inodes = match->get();
        copy_ids(inodes, result, offset);
        offset += inodes.size();
    }

    return result;
}

template<dictionary D>
void name_index<D>::copy_ids(
    const indexed_inodes& inodes, array_sequence<inode_id>& result, std::size_t offset
) {

    for (const auto& inode : inodes) {
        result[offset++] = inode.id;
    }
}
