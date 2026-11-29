---
area: bots
type: added
audience: players
title: The dashboard follows what becomes of the bots' bind-on-equip epics
---
Each bind-on-equip epic a bot finds now leaves a trail in `events.jsonl`: looted, equipped, listed at the auction house, sold there (for how much, and to a player, a bot or the house), expired, sold to a vendor, disenchanted or destroyed. The dashboard can show it next to each find. On by default (`AiPlayerbot.CoaEconomy.ItemTrail.Enable`); `MinQuality = 3` follows the rares too.
