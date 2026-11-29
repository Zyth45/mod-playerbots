---
area: bots
type: fixed
audience: admins
title: The enchanter fee default is 80 copper per level everywhere
---
A server whose `playerbots.conf` lacked `AiPlayerbot.CoaEconomy.EnchantOrders.MinFeePerLevel` still used the old 50 copper per level, while the shipped config said 80 since 3.3.1. The built-in default now matches the config: 80.
