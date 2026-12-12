#include "virtual_file_system.hpp"

#include <system_error>
#include <utility>

namespace {

struct inode_to_copy {
    inode_id id;
    std::size_t parent_index;
};

struct inode_to_remove {
    inode_id id = 0;
    std::string key;
};

std::string index_key(const inode& named_inode, const std::string& name) {

    return std::holds_alternative<directory_entries>(named_inode.contents) ? name + '/' : name;
}

bool is_valid_name(const std::string& name) {

    return !name.empty() && name != "." && name != ".." && name.find('/') == std::string::npos;
}

std::expected<std::filesystem::path, vfs_error> require_physical_file(
    const std::filesystem::path& path
) {
    if (path.empty()) return std::unexpected(vfs_error::invalid_physical_file);

    std::error_code error;
    auto physical_path = std::filesystem::absolute(path, error);
    if (error) return std::unexpected(vfs_error::invalid_physical_file);

    if (!std::filesystem::is_regular_file(physical_path, error) || error) {
        return std::unexpected(vfs_error::invalid_physical_file);
    }

    return physical_path;
}

}

virtual_file_system::virtual_file_system() {

    inodes.append(std::make_unique<inode>(inode{"", root_id, directory_entries{}}));
}

std::expected<inode_id, vfs_error> virtual_file_system::create_directory(
    inode_id parent, std::string name
) {

    return insert({std::move(name), parent, directory_entries{}});
}

std::expected<inode_id, vfs_error> virtual_file_system::attach_file(
    inode_id parent, std::string name, std::filesystem::path physical_path
) {

    auto validated_path = require_physical_file(physical_path);
    if (!validated_path) return std::unexpected(validated_path.error());

    return insert({std::move(name), parent, std::move(*validated_path)});
}

std::expected<void, vfs_error> virtual_file_system::rename(inode_id id, std::string name) {

    auto entry = editable_inode(id);
    if (!entry) return std::unexpected(entry.error());

    auto& renamed_inode = **entry;
    if (name == renamed_inode.name) return {};
    if (!is_valid_name(name)) return std::unexpected(vfs_error::invalid_name);

    auto& children = std::get<directory_entries>(inodes[renamed_inode.parent]->contents);
    if (children.contains(name)) return std::unexpected(vfs_error::name_taken);

    auto old_key = index_key(renamed_inode, renamed_inode.name);
    auto new_key = index_key(renamed_inode, name);
    link_entry(children, name, new_key, id);
    unindex(old_key, id);
    children.remove(renamed_inode.name);
    renamed_inode.name.swap(name);

    return {};
}

std::expected<void, vfs_error> virtual_file_system::move(inode_id id, inode_id parent) {

    auto entry = editable_inode(id);
    if (!entry) return std::unexpected(entry.error());

    auto& moved_inode = **entry;
    if (parent == moved_inode.parent) return {};

    auto destination = directory_at(parent);
    if (!destination) return std::unexpected(destination.error());

    if (has_ancestor(parent, id)) return std::unexpected(vfs_error::directory_cycle);
    if ((*destination)->contains(moved_inode.name)) return std::unexpected(vfs_error::name_taken);

    auto& source = std::get<directory_entries>(inodes[moved_inode.parent]->contents);
    (*destination)->add(moved_inode.name, id);
    source.remove(moved_inode.name);
    moved_inode.parent = parent;

    return {};
}

std::expected<inode_id, vfs_error> virtual_file_system::copy(inode_id id, inode_id parent) {

    auto source = editable_inode(id);
    if (!source) return std::unexpected(source.error());

    auto destination = directory_at(parent);
    if (!destination) return std::unexpected(destination.error());

    if (has_ancestor(parent, id)) return std::unexpected(vfs_error::directory_cycle);
    if ((*destination)->contains((*source)->name)) return std::unexpected(vfs_error::name_taken);

    array_sequence<inode_to_copy> subtree;
    subtree.append(inode_to_copy{id, 0});
    for (std::size_t i = 0; i < subtree.size(); ++i) {
        const auto& original = *inodes[subtree[i].id];
        if (auto* children = std::get_if<directory_entries>(&original.contents)) {
            children->for_each([&](const std::string&, inode_id child) {
                subtree.append(inode_to_copy{child, i});
            });
        } else {
            auto checked = require_physical_file(std::get<std::filesystem::path>(original.contents));
            if (!checked) return std::unexpected(checked.error());
        }
    }

    for (std::size_t i = 0; i < subtree.size(); ++i) {
        auto& pending = subtree[i];
        const auto& original = *inodes[pending.id];
        auto copy_parent = i == 0 ? parent : subtree[pending.parent_index].id;
        auto& children = std::get<directory_entries>(inodes[copy_parent]->contents);
        inode copied{original.name, copy_parent, directory_entries{}};
        if (auto* path = std::get_if<std::filesystem::path>(&original.contents)) {
            copied.contents = *path;
        }
        pending.id = insert_validated(children, std::move(copied));
    }

    return subtree[0].id;
}

std::expected<void, vfs_error> virtual_file_system::rebind(
    inode_id id, std::filesystem::path physical_path
) {

    auto entry = editable_inode(id);
    if (!entry) return std::unexpected(entry.error());

    auto* path = std::get_if<std::filesystem::path>(&(*entry)->contents);
    if (!path) return std::unexpected(vfs_error::not_a_file);

    auto validated_path = require_physical_file(physical_path);
    if (!validated_path) return std::unexpected(validated_path.error());

    *path = std::move(*validated_path);

    return {};
}

std::expected<void, vfs_error> virtual_file_system::remove(inode_id id) {

    auto entry = editable_inode(id);
    if (!entry) return std::unexpected(entry.error());

    const auto& removed_inode = **entry;
    auto& siblings = std::get<directory_entries>(inodes[removed_inode.parent]->contents);

    array_sequence<inode_to_remove> subtree;
    subtree.append(inode_to_remove{id, index_key(removed_inode, removed_inode.name)});
    for (std::size_t i = 0; i < subtree.size(); ++i) {
        const auto* children = std::get_if<directory_entries>(&inodes[subtree[i].id]->contents);
        if (!children) continue;

        children->for_each([&](const std::string& name, inode_id child) {
            subtree.append(inode_to_remove{child, index_key(*inodes[child], name)});
        });
    }

    siblings.remove(removed_inode.name);
    for (const auto& removed : subtree) {
        unindex(removed.key, removed.id);
        inodes[removed.id].reset();
    }

    return {};
}

std::expected<std::reference_wrapper<const inode>, vfs_error> virtual_file_system::at(
    inode_id id
) const {

    auto checked = check_inode(id);
    if (!checked) return std::unexpected(checked.error());

    return std::cref(*inodes[id]);
}

std::expected<inode_id, vfs_error> virtual_file_system::resolve(
    std::string_view path, inode_id start
) const {

    inode_id current = start;
    if (path.starts_with('/')) {
        current = root_id;
        path.remove_prefix(1);
    }

    while (true) {
        auto current_entry = at(current);
        if (!current_entry) return std::unexpected(current_entry.error());

        const auto& current_inode = current_entry->get();
        const auto* children = std::get_if<directory_entries>(&current_inode.contents);
        if (!children) return std::unexpected(vfs_error::not_a_directory);
        if (path.empty()) return current;

        auto separator = path.find('/');
        auto component = path.substr(0, separator);
        if (component == "..") {
            current = current_inode.parent;
        } else if (!component.empty() && component != ".") {
            auto child = children->find(std::string(component));
            if (!child) return std::unexpected(vfs_error::path_not_found);

            current = child->get();
        }

        if (separator == std::string_view::npos) return current;
        path.remove_prefix(separator + 1);
    }
}

std::expected<array_sequence<std::string>, vfs_error> virtual_file_system::complete_path(
    std::string_view path, inode_id start
) const {

    auto separator = path.rfind('/');
    auto prefix_start = separator == std::string_view::npos ? 0 : separator + 1;
    auto directory_path = path.substr(0, prefix_start);
    auto name_prefix = path.substr(prefix_start);

    auto directory_id = resolve(directory_path, start);
    if (!directory_id) return std::unexpected(directory_id.error());

    const auto& children = std::get<directory_entries>(inodes[*directory_id]->contents);
    array_sequence<std::string> completions;
    children.for_each([&](const std::string& name, inode_id child_id) {
        if (!name.starts_with(name_prefix)) return;

        std::string completion(directory_path);
        completion += name;
        if (std::holds_alternative<directory_entries>(inodes[child_id]->contents)) {
            completion += '/';
        }

        completions.append(std::move(completion));
    });

    return completions;
}

std::expected<std::string, vfs_error> virtual_file_system::full_path(inode_id id) const {

    auto checked = check_inode(id);
    if (!checked) return std::unexpected(checked.error());
    if (id == root_id) return "/";

    array_sequence<std::string_view> components;
    while (id != root_id) {
        const auto& current_inode = *inodes[id];
        components.append(std::string_view(current_inode.name));
        id = current_inode.parent;
    }

    std::string path;
    for (auto remaining = components.size(); remaining != 0; --remaining) {
        path += '/';
        path += components[remaining - 1];
    }

    return path;
}

const avl_name_index& virtual_file_system::avl_index() const noexcept {

    return avl_names;
}

const hash_name_index& virtual_file_system::hash_index() const noexcept {

    return hash_names;
}

std::expected<void, vfs_error> virtual_file_system::check_inode(inode_id id) const {
    if (id >= inodes.size()) return std::unexpected(vfs_error::unknown_inode);
    if (!inodes[id]) return std::unexpected(vfs_error::stale_inode);

    return {};
}

std::expected<directory_entries*, vfs_error> virtual_file_system::directory_at(inode_id id) {

    auto checked = check_inode(id);
    if (!checked) return std::unexpected(checked.error());

    auto* children = std::get_if<directory_entries>(&inodes[id]->contents);
    if (!children) return std::unexpected(vfs_error::not_a_directory);

    return children;
}

std::expected<inode*, vfs_error> virtual_file_system::editable_inode(inode_id id) {
    if (id == root_id) return std::unexpected(vfs_error::root_protected);

    auto checked = check_inode(id);
    if (!checked) return std::unexpected(checked.error());

    return inodes[id].get();
}

std::expected<inode_id, vfs_error> virtual_file_system::insert(inode new_inode) {
    if (!is_valid_name(new_inode.name)) return std::unexpected(vfs_error::invalid_name);

    auto children = directory_at(new_inode.parent);
    if (!children) return std::unexpected(children.error());
    if ((*children)->contains(new_inode.name)) return std::unexpected(vfs_error::name_taken);

    return insert_validated(**children, std::move(new_inode));
}

inode_id virtual_file_system::insert_validated(directory_entries& children, inode new_inode) {

    auto id = inodes.size();
    inodes.append(std::make_unique<inode>(std::move(new_inode)));
    const auto& inserted_inode = *inodes[id];
    link_entry(children, inserted_inode.name, index_key(inserted_inode, inserted_inode.name), id);

    return id;
}

bool virtual_file_system::has_ancestor(inode_id id, inode_id ancestor) const {

    while (id != root_id && id != ancestor) {
        id = inodes[id]->parent;
    }

    return id == ancestor;
}

void virtual_file_system::link_entry(
    directory_entries& children, const std::string& name, const std::string& key, inode_id id
) {

    children.add(name, id);
    avl_names.add(key, id);
    hash_names.add(key, id);
}

void virtual_file_system::unindex(const std::string& key, inode_id id) {

    avl_names.remove(key, id);
    hash_names.remove(key, id);
}
