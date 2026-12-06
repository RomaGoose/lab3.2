#pragma once

#include <concepts>
#include <cstddef>
#include <functional>
#include <optional>
#include <utility>

template<class D>
concept dictionary = requires(
    D& map, const D& view, const typename D::key_type& key, typename D::mapped_type&& value
) {
    typename D::value_type;

    requires std::same_as<
        typename D::value_type,
        std::pair<const typename D::key_type, typename D::mapped_type>
    >;

    { view.size() } -> std::same_as<std::size_t>;
    { view.contains(key) } -> std::same_as<bool>;
    { map.find(key) } -> std::same_as<
        std::optional<std::reference_wrapper<typename D::mapped_type>>
    >;
    { view.find(key) } -> std::same_as<
        std::optional<std::reference_wrapper<const typename D::mapped_type>>
    >;
    { map.at(key) } -> std::same_as<typename D::mapped_type&>;
    { view.at(key) } -> std::same_as<const typename D::mapped_type&>;
    { map.add(key, std::move(value)) } -> std::same_as<bool>;
    { map.remove(key) } -> std::same_as<bool>;
    { map.try_emplace(key, std::move(value)) } -> std::same_as<
        std::pair<typename D::mapped_type&, bool>
    >;
};
