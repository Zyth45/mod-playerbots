### "do join" no longer risks a crash
An order given as "do <action>" now reaches the bot with the player who gave it. "do join" looked for that player's group without knowing the player, which could crash the server.
