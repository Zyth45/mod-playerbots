/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_FIREDLIST_H
#define PLAYERBOTS_FIREDLIST_H

#include <algorithm>
#include <utility>
#include <vector>

// 3.7.0: the few triggers that fired in a pass, with their event: a vector rather than a hash table, as most passes have
// none or one for more than a hundred looked at.
template <typename Key, typename Value>
class FiredList
{
public:
    bool Empty() const { return fired.empty(); }
    void Add(Key key, Value const& value) { fired.emplace_back(key, value); }

    // nullptr: it has not fired.
    Value* Find(Key key)
    {
        auto const found = std::find_if(fired.begin(), fired.end(), [key](auto const& one) { return one.first == key; });
        return found == fired.end() ? nullptr : &found->second;
    }

private:
    std::vector<std::pair<Key, Value>> fired;
};

#endif
