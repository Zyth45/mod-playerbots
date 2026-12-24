/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_ECONOMY_BOT_AUCTIONS_H
#define COA_ECONOMY_BOT_AUCTIONS_H

#include "ObjectGuid.h"

class Player;

// CoA Economy: random bots use the auction house like players (AiPlayerbot.CoaEconomy.BotAuctions.*, off
// by default). At an auctioneer a bot collects its auction mail (gold of its sales, items it won), lists the loot
// its item usage marks for the auction house, and buys an upgrade (CoA Combat's CoaGearScore::UpgradeGain) or a
// bag it can afford. Everything goes through the core's own auction packets (deposit, cut, mails), so the
// house bot's market learns these sales as real ones.
//
// Threads: the bot's AI runs on its map's thread, the auction house belongs to the world thread. The AI only
// queues a visit; the world thread runs it between two map updates (WorldScript::OnUpdate).
namespace CoaEconomy::BotAuctions
{
    bool IsEnabled();

    // A visit happened less than VisitCooldownMinutes ago.
    bool IsOnCooldown(ObjectGuid bot);

    // Map thread: the bot stands by an auctioneer. False when the visit is not queued (off, cooldown, queue full).
    bool RequestVisit(Player* bot, ObjectGuid auctioneer);

    // 3.7.0: the bot's last turn at the house left this piece for a vendor, who pays it better once the cut is taken. No
    // reason to go to an auctioneer any more, and a vendor stop sells it whatever its quality. Any thread.
    bool IsLeftForVendor(ObjectGuid item);
    void ForgetLeftForVendor(ObjectGuid item);

    // 3.2 (BotAuctions.Shop.*): the bot has gold enough to buy an upgrade and its last visit is old enough, so it goes
    // to an auctioneer even with nothing to sell.
    bool WantsToShop(Player* bot);

    // 3.2: its visit is queued and not run yet (City Life keeps the bot by its auctioneer meanwhile: the core's
    // auction handlers refuse a bot more than 5.5 yards away).
    bool HasPendingVisit(ObjectGuid bot);

    // 3.2 (BuyLog): the way of a bot to an auctioneer, before RequestVisit, counted for the hourly "auction visits"
    // line. Sought: its business picked the auctioneer as the next NPC; Picked: a wander took an auctioneer as its
    // target (Station: City Life's pick); GivenUp: the wander dropped it, no walkable way in a capital; TimedOut: the
    // wander ended before the bot got there. Reached is "asked" (RequestVisit runs at every auctioneer reached).
    enum class Way { Sought, Picked, Station, GivenUp, TimedOut };
    void NoteWay(Way way);
    // 3.2 (BuyLog): a wander heading for an auctioneer it never reached was replaced by another activity
    // (NewRpgStatus of the next one; 99: a reset).
    void NoteLeftFor(int nextStatus);
    // 3.2 (BuyLog): an auctioneer given up on the way, why (CoaSafeMove::GiveUp: 1 gone, 2 no way, 3 refusals) and
    // in which capital.
    void NoteGiveUp(int why, char const* capital);
    // 3.2 (BuyLog): a "no way" give-up: its reason (CoaSafeMove::NoWayReason), the auctioneer's entry, where the
    // bot stood and how far the path's end stayed from the NPC. Reasons counted, the first few kept as samples.
    // 3.2.1: the samples kept per capital (8 an hour each).
    void NoteNoWay(char const* capital, char const* reason, uint32 entry, float x, float y, float z, float gap);
    // 3.2.1 (BuyLog): a wander that ended before its auctioneer was reached ("not reached"), per capital, with a few
    // samples: the auctioneer's entry, where the bot stood, how far from the NPC, moving or not, refused moves in a row.
    // 3.2.2 (BuyLog): the island check of a "no way" give-up (CoaSafeMove::Unstick: 0 its path reaches the known stop,
    // 1 walked off, 2 teleported, 3 the visit given up, 4 no known stop), counted for the hourly line.
    void NoteUnstick(int how);
    // 3.2.2: and how long ago the wander's action last ran, the NPC in interaction reach or not, the last action run.
    void NoteNotReached(char const* capital, uint32 entry, float x, float y, float z, float toNpc, bool moving,
                        uint32 refusals, uint32 ranSecondsAgo, bool inReach, char const* lastAction);
    // 3.2 (BuyLog): a WantsToShop check, and why it said no.
    enum class ShopNo { Poor, Interval };
    void NoteShopNo(ShopNo why);

    // A bot's trading character, stable per character (GUID hash), each in [0, 1]:
    //   thrift   how little of its gold it spends;
    //   patience how close to the market price it lists (an impatient bot undercuts more).
    // The souls of IA MIND can later replace this hash.
    struct Traits
    {
        float thrift = 0.5f;
        float patience = 0.5f;
    };
    Traits TraitsFor(ObjectGuid guid);
}

#endif
