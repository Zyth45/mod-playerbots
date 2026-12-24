### Bot arena matches start without waiting
Bot arena teams used to queue one by one, and two teams that could not meet waited there for up to ten minutes. Now the server picks two teams that can play each other every five seconds and queues them together, up to one match more than you asked for, so your 2v2 and 3v3 matches keep going. Two teams never play each other twice in a row while there is a third one. If you wait in the rated queue, the next bot team that suits your rating is yours before any match between bots, and a team with a player in it is never queued by the server.

### Arena bots live for the arena
The bots of the arena teams now stay out of battlegrounds between bots, take no flight, and keep their PvP gear on between their matches. They still join a battleground when a player's side is short.

### The number of arena bots follows the size of your server
4 % of your bots now live for the arena (`AiPlayerbot.RandomBotArenaPct`): about 60 on a server of 1,500, in 12 teams of 2v2 and 12 of 3v3. They are never more than 15 % of the bots that reached level 60 (`AiPlayerbot.RandomBotArenaMaxPctOfLevel60`), so on a new server the first ones go to dungeons and heroics. A small server has fewer matches between bots, but always a few teams ready for a player who queues; these live like the other bots the rest of the time.
Team counts you changed yourself (`RandomBotArenaTeam2v2Count`, `RandomBotArenaTeam3v3Count`) are kept as they are. If they are still at 12 and 16, the defaults, they now follow this share, even if you chose these two numbers on purpose.
