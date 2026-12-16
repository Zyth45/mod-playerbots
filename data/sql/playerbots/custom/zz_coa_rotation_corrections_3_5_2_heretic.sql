-- CoA Bots 3.5.2: the Cultist Heretic (healer) ran out of mana much more than the other healers (player reports, 11/12
-- and 16/12). Default rotation only (owner 0); rows with owner <> 0 (a player's own rotation) are never touched.
-- Re-runnable. Rotations are cached per process: the change shows after a restart.
--
-- Sanity Tap (802575, level 14) is free, has no cooldown and gives back 20% of the missing mana. The rotation asked for
-- it under 15% mana only ("low mana"), or at the very bottom, under a Gaze of C'Thun that was always ready. It is now
-- also cast under 65% mana ("high mana", AiPlayerbot.HighMana), below every heal of the rotation and above its attacks.

INSERT INTO playerbots_custom_strategy (name, idx, owner, action_line)
SELECT 'cultist-heretic', MAX(idx) + 1, 0, 'high mana>cast::Sanity Tap!83.2'
  FROM playerbots_custom_strategy
 WHERE owner = 0 AND name = 'cultist-heretic'
HAVING COUNT(*) > 0 AND SUM(action_line = 'high mana>cast::Sanity Tap!83.2') = 0;
