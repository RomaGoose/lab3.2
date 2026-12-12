#pragma once

#include "array_sequence.hpp"
#include "name_index.hpp"

#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <variant>

using directory_entries = hash_map<std::string, inode_id>;

enum class vfs_error {
    invalid_name,
    name_taken,
    unknown_inode,
    stale_inode,
    root_protected,
    not_a_directory,
    not_a_file,
    directory_cycle,
    path_not_found,
    invalid_physical_file,
};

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

        [[nodiscard]] std::expected<inode_id, vfs_error> create_directory(
            inode_id parent, std::string name
        );
        [[nodiscard]] std::expected<inode_id, vfs_error> attach_file(
            inode_id parent, std::string name, std::filesystem::path physical_path
        );
        [[nodiscard]] std::expected<void, vfs_error> rename(inode_id id, std::string name);
        [[nodiscard]] std::expected<void, vfs_error> move(inode_id id, inode_id parent);
        [[nodiscard]] std::expected<inode_id, vfs_error> copy(inode_id id, inode_id parent);
        [[nodiscard]] std::expected<void, vfs_error> rebind(
            inode_id id, std::filesystem::path physical_path
        );
        [[nodiscard]] std::expected<void, vfs_error> remove(inode_id id);

        [[nodiscard]] std::expected<std::reference_wrapper<const inode>, vfs_error> at(
            inode_id id
        ) const;
        [[nodiscard]] std::expected<inode_id, vfs_error> resolve(
            std::string_view path, inode_id start = root_id
        ) const;
        [[nodiscard]] std::expected<array_sequence<std::string>, vfs_error> complete_path(
            std::string_view path, inode_id start = root_id
        ) const;
        [[nodiscard]] std::expected<std::string, vfs_error> full_path(inode_id id) const;

        [[nodiscard]] const avl_name_index& avl_index() const noexcept;
        [[nodiscard]] const hash_name_index& hash_index() const noexcept;

    private:
        std::expected<void, vfs_error> check_inode(inode_id id) const;
        std::expected<directory_entries*, vfs_error> directory_at(inode_id id);
        std::expected<inode*, vfs_error> editable_inode(inode_id id);
        std::expected<inode_id, vfs_error> insert(inode new_inode);
        inode_id insert_validated(directory_entries& children, inode new_inode);
        bool has_ancestor(inode_id id, inode_id ancestor) const;
        void link_entry(
            directory_entries& children, const std::string& name, const std::string& key, inode_id id
        );
        void unindex(const std::string& key, inode_id id);
};
