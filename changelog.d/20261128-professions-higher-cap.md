---
area: bots
type: added
audience: admins
title: "Option: Inscription and Jewelcrafting for bots on realms capped above level 60"
---
Since 3.3.1 the bots have neither Inscription nor Jewelcrafting, and by default that stays so on every realm. A realm that goes past level 60 (Outland and Northrend open) can now give them back with `AiPlayerbot.CoaEconomy.Professions.KeepOnHigherCap = 1`: new bots can get both professions from the profession draw, and gems, glyphs and jewelcrafted jewelry are made, learned and listed as before 3.3.1. Bots that already swapped them away in 3.3.1 keep their replacement profession. A realm capped at 60 or less never changes, whatever the value.
