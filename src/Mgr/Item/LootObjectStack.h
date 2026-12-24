/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_LOOTOBJECTSTACK_H
#define PLAYERBOTS_LOOTOBJECTSTACK_H

#include <map>

#include "ObjectGuid.h"

class AiObjectContext;
class GameObject;
class Player;
class WorldObject;

struct ItemTemplate;

class LootStrategy
{
public:
    LootStrategy() {}
    virtual ~LootStrategy(){};
    virtual bool CanLoot(ItemTemplate const* proto, AiObjectContext* context) = 0;
    virtual std::string const GetName() = 0;
};

class LootObject
{
public:
    LootObject() : skillId(0), reqSkillValue(0), reqItem(0) {}
    LootObject(Player* bot, ObjectGuid guid);
    LootObject(LootObject const& other);
    LootObject& operator=(LootObject const& other) = default;

    bool IsEmpty() { return !guid; }
    bool IsLootPossible(Player* bot);
    // The pick or knife a gathering profession asks for, carried or equipped: any item of the tool's category (The
    // Skin-Peeler 9000 is a skinning knife), or one of the old picks and knives. True for a profession that asks for none.
    static bool HasGatherTool(Player* bot, uint32 skillId);
    void Refresh(Player* bot, ObjectGuid guid);
    WorldObject* GetWorldObject(Player* bot);
    ObjectGuid guid;

    uint32 skillId;
    uint32 reqSkillValue;
    uint32 reqItem;

    // A chest that is neither consumed on loot nor on a restock timer rolls fresh loot for every opener:
    // a bot opens it once, unless it still needs a quest item from it.
    static void RememberOpened(Player* bot, GameObject const* go);
    static bool NeedsQuestItemFrom(Player* bot, GameObject const* go);

private:
    static bool IsNeededForQuest(Player* bot, uint32 itemId);
    static bool IsRerolledChest(GameObject const* go);
    static bool HasOpened(Player* bot, GameObject const* go);
};

class LootTarget
{
public:
    LootTarget(ObjectGuid guid);
    LootTarget(LootTarget const& other);

public:
    LootTarget& operator=(LootTarget const& other);
    bool operator<(LootTarget const& other) const;

public:
    ObjectGuid guid;
    time_t asOfTime;
};

class LootTargetList : public std::set<LootTarget>
{
public:
    void shrink(time_t fromTime);
};

class LootObjectStack
{
public:
    LootObjectStack(Player* bot) : bot(bot) {}

    bool Add(ObjectGuid guid);
    void Remove(ObjectGuid guid);
    // Drops it, and refuses it for this long.
    void Pass(ObjectGuid guid, uint32 forMs);
    void Clear();
    bool CanLoot(float maxDistance);
    LootObject GetLoot(float maxDistance = 0);

private:
    LootObject GetNearest(float maxDistance = 0);

    Player* bot;
    LootTargetList availableLoot;
    std::map<ObjectGuid, uint32> passedAtMs;  // when each loot passed may be taken again
};

#endif
