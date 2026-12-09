#pragma once

#include "array_sequence.hpp"
#include "hash_map.hpp"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <variant>

using inode_id = std::size_t;
using directory_entries = hash_map<std::string, inode_id>;

struct inode {
    std::string name;
    inode_id parent;
    std::variant<directory_entries, std::filesystem::path> contents;
};

class virtual_file_system {
    private:
        array_sequence<std::unique_ptr<inode>> inodes;

    public:
        static constexpr inode_id root_id = 0;

        virtual_file_system();
        virtual_file_system(const virtual_file_system&) = delete;
        virtual_file_system& operator=(const virtual_file_system&) = delete;

        inode_id create_directory(inode_id parent, std::string name);
        inode_id attach_file(
            inode_id parent, std::string name, std::filesystem::path physical_path
        );

        const inode& at(inode_id id) const;
        inode_id resolve(std::string_view path, inode_id start = root_id) const;
        std::string full_path(inode_id id) const;

    private:
        const std::unique_ptr<inode>& slot_at(inode_id id) const;
        inode_id insert(inode new_inode);
};
