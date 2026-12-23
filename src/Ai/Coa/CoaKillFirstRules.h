/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_KILL_FIRST_RULES_H
#define PLAYERBOTS_COA_KILL_FIRST_RULES_H

#include <cstdint>

// Adds the damage dealers kill before the boss, by creature: those whose spells do not tell why they matter
// (CoaDungeonPriorities finds healers, shielders and totems by itself). Read by the standalone test.
namespace CoaKillFirst
{
    struct Row
    {
        std::uint32_t map;    // 0: Lethon and his shades walk the open world
        std::uint32_t entry;
        bool rangedOnly;      // melee bots stay off it
        std::uint32_t cast;   // only while it casts this, 0 for always. Its own fight does not matter then.
    };

    inline constexpr Row ROWS[] = {
        {509, 15555, false, 0},          // Hive'Zara Larva, Ayamiss: reaches the altar and eats the paralysed player
        {509, 15527, false, 0},          // Mana Fiend, Moam: what they still hold goes to him when he wakes, 20 s later
        {90, 9780710, true, 0},          // Walking Bomb, Thermaplugg: explodes on the player it follows
        {90, 7915, true, 0},             // Walking Bomb, the classic one
        {531, 15630, false, 0},          // Spawn of Fankriss: enrages after 30 s
        {329, 11197, false, 0},          // Mindless Skeleton, Baron Rivendare: his Death Pact heals him off them
        {329, 11054, false, 0},          // Crimson Rifleman, Cannon Master Willey
        {329, 9780720, false, 0},        // the CoA rifleman of the same fight
        {884, 978084, false, 0},         // Kaldros' witches: Chain Lightning and Siren Synapse from afar
        {309, 14915, false, 2118119},    // Spider Egg, Mar'li: killed while it hatches (10 s), it gives no spider
        {0, 15261, false, 0},            // Spirit Shade, Lethon: heals him when it reaches him
        {1, 15261, false, 0},
    };

    // How far the bots go for them: Ayamiss' altar and Kaldros' witches stand 40 yd from the fight.
    inline constexpr float REACH = 45.0f;

    inline bool HasRowsFor(std::uint32_t map)
    {
        for (Row const& row : ROWS)
            if (row.map == map)
                return true;
        return false;
    }

    // Whether melee bots stay off something on this map.
    inline bool HasRangedOnlyFor(std::uint32_t map)
    {
        for (Row const& row : ROWS)
            if (row.map == map && row.rangedOnly)
                return true;
        return false;
    }

    inline Row const* Find(std::uint32_t map, std::uint32_t entry)
    {
        for (Row const& row : ROWS)
            if (row.map == map && row.entry == entry)
                return &row;
        return nullptr;
    }
}

#endif
