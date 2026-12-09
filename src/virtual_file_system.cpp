#include "virtual_file_system.hpp"

#include <stdexcept>
#include <utility>

namespace {

struct inode_to_remove {
    inode_id id = 0;
    std::string key;
};

auto& require_directory(auto& candidate_inode) {

    auto* children = std::get_if<directory_entries>(&candidate_inode.contents);
    if (!children) throw std::invalid_argument("inode is not a directory");

    return *children;
}

std::string index_key(const inode& named_inode, const std::string& name) {

    return std::holds_alternative<directory_entries>(named_inode.contents) ? name + '/' : name;
}

void validate_name(const std::string& name) {

    if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos) {
        throw std::invalid_argument("invalid virtual name");
    }
}

void require_free_name(const directory_entries& children, const std::string& name) {

    if (children.contains(name)) {
        throw std::invalid_argument("virtual name already exists in this directory");
    }
}

std::filesystem::path require_physical_file(const std::filesystem::path& path) {
    if (path.empty()) throw std::invalid_argument("physical file path is empty");

    auto physical_path = std::filesystem::absolute(path);
    if (!std::filesystem::is_regular_file(physical_path)) {
        throw std::invalid_argument("physical path must refer to an existing regular file");
    }

    return physical_path;
}

}

virtual_file_system::virtual_file_system() {

    inodes.append(std::make_unique<inode>(inode{"", root_id, directory_entries{}}));
}

inode_id virtual_file_system::create_directory(inode_id parent, std::string name) {

    return insert({std::move(name), parent, directory_entries{}});
}

inode_id virtual_file_system::attach_file(
    inode_id parent, std::string name, std::filesystem::path physical_path
) {
    return insert({std::move(name), parent, require_physical_file(physical_path)});
}

void virtual_file_system::rename(inode_id id, std::string name) {

    auto& renamed_inode = editable_inode(id);
    if (name == renamed_inode.name) return;

    validate_name(name);
    auto& children = directory_at(renamed_inode.parent);
    require_free_name(children, name);

    const auto old_key = index_key(renamed_inode, renamed_inode.name);
    const auto new_key = index_key(renamed_inode, name);
    link_entry(children, name, new_key, id);
    unindex(old_key, id);
    children.remove(renamed_inode.name);
    renamed_inode.name.swap(name);
}

void virtual_file_system::move(inode_id id, inode_id parent) {

    auto& moved_inode = editable_inode(id);
    if (parent == moved_inode.parent) return;

    auto& destination = directory_at(parent);
    for (auto ancestor = parent; ancestor != root_id; ancestor = at(ancestor).parent) {
        if (ancestor == id) throw std::invalid_argument("cannot move a directory into its subtree");
    }
    require_free_name(destination, moved_inode.name);

    auto& source = directory_at(moved_inode.parent);
    destination.add(moved_inode.name, id);

    source.remove(moved_inode.name);
    moved_inode.parent = parent;
}

void virtual_file_system::rebind(inode_id id, std::filesystem::path physical_path) {

    auto* path = std::get_if<std::filesystem::path>(&editable_inode(id).contents);
    if (!path) throw std::invalid_argument("inode is not a file");

    *path = require_physical_file(physical_path);
}

void virtual_file_system::remove(inode_id id) {

    const auto& removed_inode = editable_inode(id);
    auto& siblings = directory_at(removed_inode.parent);

    array_sequence<inode_to_remove> subtree;
    subtree.append(inode_to_remove{id, index_key(removed_inode, removed_inode.name)});
    for (std::size_t i = 0; i < subtree.size(); ++i) {
        const auto* children = std::get_if<directory_entries>(&at(subtree[i].id).contents);
        if (!children) continue;

        children->for_each([&](const std::string& name, inode_id child) {
            subtree.append(inode_to_remove{child, index_key(at(child), name)});
        });
    }

    siblings.remove(removed_inode.name);
    for (const auto& removed : subtree) {
        unindex(removed.key, removed.id);
        inodes[removed.id].reset();
    }
}

const inode& virtual_file_system::at(inode_id id) const {

    require_inode(id);

    return *inodes[id];
}

inode_id virtual_file_system::resolve(std::string_view path, inode_id start) const {

    inode_id current = start;
    if (path.starts_with('/')) {
        current = root_id;
        path.remove_prefix(1);
    }

    while (!path.empty()) {
        const auto separator = path.find('/');
        const auto component = path.substr(0, separator);
        const auto& current_inode = at(current);
        const auto& children = require_directory(current_inode);
        if (component == "..") {
            current = current_inode.parent;
        } else if (!component.empty() && component != ".") {
            const auto child = children.find(std::string(component));
            if (!child) throw std::out_of_range("virtual path component not found");

            current = child->get();
        }

        if (separator == std::string_view::npos) return current;
        path.remove_prefix(separator + 1);
    }

    require_directory(at(current));

    return current;
}

std::string virtual_file_system::full_path(inode_id id) const {
    if (id == root_id) return "/";

    array_sequence<std::string_view> components;
    while (id != root_id) {
        const auto& current_inode = at(id);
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

void virtual_file_system::require_inode(inode_id id) const {
    if (id >= inodes.size()) throw std::out_of_range("invalid inode ID");
    if (!inodes[id]) throw std::out_of_range("inode has been removed");
}

directory_entries& virtual_file_system::directory_at(inode_id id) {

    require_inode(id);

    return require_directory(*inodes[id]);
}

inode& virtual_file_system::editable_inode(inode_id id) {
    if (id == root_id) throw std::invalid_argument("cannot edit the root inode");

    require_inode(id);

    return *inodes[id];
}

inode_id virtual_file_system::insert(inode new_inode) {

    validate_name(new_inode.name);
    auto& children = directory_at(new_inode.parent);
    require_free_name(children, new_inode.name);

    const inode_id id = inodes.size();
    inodes.append(std::make_unique<inode>(std::move(new_inode)));
    const auto& inserted_inode = *inodes[id];
    link_entry(children, inserted_inode.name, index_key(inserted_inode, inserted_inode.name), id);

    return id;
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
