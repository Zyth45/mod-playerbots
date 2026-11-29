---
area: bots
type: added
audience: players
title: Killing a High-Risk bot pays a small reward
---
A player who kills an enemy bot that is in High-Risk, in the open world and on an honorable kill (the bot level 15 or more, not grey to you), now takes the gold of one creature of the bot's level, plus a grey junk item of its level. Never the bot's own gear: the High-Risk chest stays for player kills. It is capped so it cannot be farmed: 10 rewarded kills per account and day, and at most the bot's level x 1 silver of gold a day (60 silver at level 60); the same bot pays you once in 30 minutes, and your own bots, your group and the bots you command pay nothing. The counts are kept in the database, so a relog or a restart does not reset them. On by default; `AiPlayerbot.CoaEconomy.HighRiskReward.Enable = 0` turns it off (issue #63).
