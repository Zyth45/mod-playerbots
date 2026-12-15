/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COABOTMAILRULES_H
#define _PLAYERBOT_COABOTMAILRULES_H

#include <cstdint>
#include <string>
#include <vector>

// CoA Economy 3.4.7 (bot mail): the auction house's mail a random bot has emptied (its gold and items taken by
// CoaBotAuctions at the house) is never opened again; the core only drops it when it expires, 30 days later
// (841 787 letters to random bots on one realm, 93 % empty auction letters). An empty one goes at once
// (BotMail.DeleteEmptyAuctionMail), and the stock in the background after start-up (BotMail.StartupPurge), by bounded
// batches. Never a player's letter, never a letter to a player, an alt-bot or an addclass bot.
namespace CoaBotMailRules
{
constexpr std::uint8_t MailAuction = 2;  // MAIL_AUCTION: sent by an auction house

struct MailView
{
    std::uint8_t messageType = 0;
    std::uint64_t money = 0;
    std::uint64_t cod = 0;
    bool hasItems = false;
    std::uint32_t deliverTime = 0;
};

// The house's letter that brings back an auction ended without a sale: its subject is "item:random:answer:id:count",
// answer 3 (AUCTION_EXPIRED). A cancelled auction (5) is not one.
inline bool ReturnedUnsold(std::uint8_t messageType, std::string const& subject)
{
    if (messageType != MailAuction)
        return false;
    std::size_t const first = subject.find(':');
    std::size_t const second = first == std::string::npos ? first : subject.find(':', first + 1);
    return second != std::string::npos && subject.compare(second, 3, ":3:") == 0;
}

// An auction house's letter to a random bot, delivered, with no gold, no item and no cash on delivery left in it.
inline bool EmptyAuctionMail(MailView const& mail, std::uint32_t now, bool receiverIsRandomBot)
{
    return receiverIsRandomBot && mail.messageType == MailAuction && !mail.money && !mail.cod && !mail.hasItems &&
           mail.deliverTime <= now;
}

// The start-up purge's batch: the ids of at most `limit` such letters of these receivers (random bots' characters),
// past `afterId` in id order (a batch whose deletion is still queued is never read twice). The same rule as
// EmptyAuctionMail, in SQL.
inline std::string EmptyAuctionMailIds(std::vector<std::uint32_t> const& receivers, std::uint32_t afterId,
                                       std::uint32_t limit, std::uint32_t now)
{
    std::string sql = "SELECT id FROM mail WHERE messageType = " + std::to_string(MailAuction) +
                      " AND money = 0 AND cod = 0 AND has_items = 0 AND deliver_time <= " + std::to_string(now) +
                      " AND receiver IN (";
    for (std::size_t i = 0; i < receivers.size(); ++i)
        sql += (i ? "," : "") + std::to_string(receivers[i]);
    return sql + ") AND id > " + std::to_string(afterId) + " ORDER BY id LIMIT " + std::to_string(limit);
}

// The same letters, counted (logged before the purge, so the admin sees why the start-up lasts).
inline std::string EmptyAuctionMailCount(std::vector<std::uint32_t> const& receivers, std::uint32_t now)
{
    std::string sql = "SELECT COUNT(*) FROM mail WHERE messageType = " + std::to_string(MailAuction) +
                      " AND money = 0 AND cod = 0 AND has_items = 0 AND deliver_time <= " + std::to_string(now) +
                      " AND receiver IN (";
    for (std::size_t i = 0; i < receivers.size(); ++i)
        sql += (i ? "," : "") + std::to_string(receivers[i]);
    return sql + ")";
}

// The start-up purge's receivers: the characters of the random bots' accounts (type 1). A player's account is never in
// this table; a player's addclass bots are type 2, left alone.
constexpr char const* RandomBotAccounts = "SELECT account_id FROM playerbots_account_type WHERE account_type = 1";

// "1,2,3" for an IN list.
inline std::string IdList(std::vector<std::uint32_t> const& ids)
{
    std::string out;
    for (std::size_t i = 0; i < ids.size(); ++i)
        out += (i ? "," : "") + std::to_string(ids[i]);
    return out;
}
}  // namespace CoaBotMailRules

#endif
