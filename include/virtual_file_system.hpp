#pragma once

#include "array_sequence.hpp"
#include "name_index.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <variant>

using directory_entries = hash_map<std::string, inode_id>;

struct inode {
    std::string name;
    inode_id parent;
    std::variant<directory_entries, std::filesystem::path> contents;
};

class virtual_file_system {
    private:
        array_sequence<std::unique_ptr<inode>> inodes;
        avl_name_index avl_names;
        hash_name_index hash_names;

    public:
        static constexpr inode_id root_id = 0;

        virtual_file_system();
        virtual_file_system(const virtual_file_system&) = delete;
        virtual_file_system& operator=(const virtual_file_system&) = delete;

        inode_id create_directory(inode_id parent, std::string name);
        inode_id attach_file(
            inode_id parent, std::string name, std::filesystem::path physical_path
        );
        void rename(inode_id id, std::string name);
        void move(inode_id id, inode_id parent);
        void rebind(inode_id id, std::filesystem::path physical_path);
        void remove(inode_id id);

        const inode& at(inode_id id) const;
        inode_id resolve(std::string_view path, inode_id start = root_id) const;
        std::string full_path(inode_id id) const;

        const avl_name_index& avl_index() const noexcept;
        const hash_name_index& hash_index() const noexcept;

    private:
        void require_inode(inode_id id) const;
        directory_entries& directory_at(inode_id id);
        inode& editable_inode(inode_id id);
        inode_id insert(inode new_inode);
        void link_entry(
            directory_entries& children, const std::string& name, const std::string& key, inode_id id
        );
        void unindex(const std::string& key, inode_id id);
};
