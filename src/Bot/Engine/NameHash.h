/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_NAMEHASH_H
#define PLAYERBOTS_NAMEHASH_H

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

// 3.7.0: names looked up without a std::string made for it (a literal over 15 characters allocated one at each read).
struct NameHash
{
    using is_transparent = void;
    std::size_t operator()(std::string_view name) const { return std::hash<std::string_view>{}(name); }
};

template <typename T>
using NameMap = std::unordered_map<std::string, T, NameHash, std::equal_to<>>;

#endif
