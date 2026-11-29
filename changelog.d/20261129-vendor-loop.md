---
area: bots
type: fixed
audience: players
title: "Bots no longer walk back and forth to a vendor that buys nothing"
---
A bot whose bags were mostly auction-house loot kept going to a vendor at each idle turn although the vendor took none of it (the auction house is that loot's way out), and spent its time walking there instead of playing. A bot now goes to a vendor only for what the vendor will really buy, a stop that sold nothing waits 30 minutes before the next one, and an auctioneer visit refused because the queue is full is tried again 5 minutes later instead of at once. Bind-on-equip epics are still never sold to a vendor.
