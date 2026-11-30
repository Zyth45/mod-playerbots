---
area: bots
type: changed
audience: players
title: "Random bots accept a gift through the trade window"
---
A random bot now takes a gift from a player who is neither its master nor in its group: the trade goes through only when the bot gives nothing back (no item, no gold), then the bot thanks the player and treats the gift as its own loot (it wears it if it is an upgrade). Not in combat, battlegrounds, arenas or dungeons, and one gift window per player every 10 seconds. Any other trade with a stranger is still refused politely. The gift follows `AiPlayerbot.EnableRandomBotTrading`: refused at 0, accepted at 1, 2 (buy only) and 3 (sell only), since the bot neither buys nor sells.
