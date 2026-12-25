### Dire Maul: the Call of the Grave guard is off by default
`AiPlayerbot.CoaCombat.CallOfTheGrave.Enable` now defaults to 0. This guard had never run in a release, and it is not ready: the curse was not removed first, and the melee could stay away from their target. I will fix it and test it before turning it on.
