#include "virtual_file_system.hpp"

#include <stdexcept>
#include <utility>

namespace {

auto& require_directory(auto& candidate_inode) {

    auto* children = std::get_if<directory_entries>(&candidate_inode.contents);
    if (!children) throw std::invalid_argument("inode is not a directory");

    return *children;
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
    if (physical_path.empty()) throw std::invalid_argument("physical file path is empty");

    physical_path = std::filesystem::absolute(physical_path);
    if (!std::filesystem::is_regular_file(physical_path)) {
        throw std::invalid_argument("physical path must refer to an existing regular file");
    }

    return insert({std::move(name), parent, std::move(physical_path)});
}

const inode& virtual_file_system::at(inode_id id) const {

    return *slot_at(id);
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

const std::unique_ptr<inode>& virtual_file_system::slot_at(inode_id id) const {
    if (id >= inodes.size()) throw std::out_of_range("invalid inode ID");
    if (!inodes[id]) throw std::out_of_range("inode has been removed");

    return inodes[id];
}

inode_id virtual_file_system::insert(inode new_inode) {

    const auto& name = new_inode.name;
    if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos) {
        throw std::invalid_argument("invalid virtual name");
    }

    auto& children = require_directory(*slot_at(new_inode.parent));
    const inode_id id = inodes.size();
    inodes.append(std::make_unique<inode>(std::move(new_inode)));
    try {
        if (!children.add(inodes.last()->name, id)) {
            throw std::invalid_argument("virtual name already exists in this directory");
        }
    } catch (...) {
        inodes.last().reset();
        inodes.pop_last();
        throw;
    }

    return id;
}
