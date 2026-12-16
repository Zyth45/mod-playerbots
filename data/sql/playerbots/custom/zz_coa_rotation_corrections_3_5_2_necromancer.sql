-- CoA Bots 3.5.2: Necromancer bots and alts did not raise their undead (player report, 16/12).
-- Default rotations only (owner 0). Rows are chosen by their CONTENT (name + owner 0 + action_line), never by id or idx.
-- Re-runnable: once applied it changes nothing. Rows with owner <> 0 (a player's own rotation) are never touched.
-- Rotations are cached per process (CustomStrategy::actionLinesCache): the change shows after a restart.
--
-- Why nothing was raised:
--  - the first minion of the class, Raise: Lesser Skeletal Warrior (500970, level 1), was in no rotation, so no
--    Necromancer had a minion before its level 14 rank, Raise: Greater Skeletal Warrior (504901);
--  - Death and Rime did not name the Greater Skeletal Warrior either, and their other raises sat under attacks without
--    a cooldown (Crypt Swarm 80, Lichfrost 83) that were ready on every update;
--  - Animation had it at 82, under "target has aura::Blight > Lichfrost" (83.5), ready as long as Blight lasts.
--
-- The warrior now comes before those attacks in the three specializations. "can cast" does not ask for it again while
-- it stands. It takes 1 Life Force of the 2 every Necromancer has. The raises that take more (Crypt Fiend 2,
-- Abomination 3) would dismiss it, and it would dismiss them in turn: they now wait until no minion stands.

DROP PROCEDURE IF EXISTS coa352nec_set;
DROP PROCEDURE IF EXISTS coa352nec_add;
DELIMITER $$
CREATE PROCEDURE coa352nec_set(IN p_name VARCHAR(255), IN p_old TEXT, IN p_new TEXT)
BEGIN
  IF NOT EXISTS (SELECT 1 FROM playerbots_custom_strategy WHERE owner = 0 AND name = p_name AND action_line = p_new) THEN
    UPDATE playerbots_custom_strategy SET action_line = p_new WHERE owner = 0 AND name = p_name AND action_line = p_old;
  ELSE
    DELETE FROM playerbots_custom_strategy WHERE owner = 0 AND name = p_name AND action_line = p_old;
  END IF;
END$$
CREATE PROCEDURE coa352nec_add(IN p_name VARCHAR(255), IN p_line TEXT)
BEGIN
  IF EXISTS (SELECT 1 FROM playerbots_custom_strategy WHERE owner = 0 AND name = p_name)
     AND NOT EXISTS (SELECT 1 FROM playerbots_custom_strategy WHERE owner = 0 AND name = p_name AND action_line = p_line) THEN
    INSERT INTO playerbots_custom_strategy (name, idx, owner, action_line)
    SELECT p_name, MAX(idx) + 1, 0, p_line FROM playerbots_custom_strategy WHERE owner = 0 AND name = p_name;
  END IF;
END$$
DELIMITER ;

-- 1. Animation: the warrior it already had, above Lichfrost.
CALL coa352nec_set('necromancer-animation', 'can cast::Raise: Greater Skeletal Warrior>cast::Raise: Greater Skeletal Warrior!82',
                   'can cast::Raise: Greater Skeletal Warrior>cast::Raise: Greater Skeletal Warrior!88.6');
CALL coa352nec_add('necromancer-animation', 'can cast::Raise: Lesser Skeletal Warrior>cast::Raise: Lesser Skeletal Warrior!88.6');

-- 2. Death and Rime: the warrior of their level.
CALL coa352nec_add('necromancer-death', 'can cast::Raise: Greater Skeletal Warrior>cast::Raise: Greater Skeletal Warrior!88.6');
CALL coa352nec_add('necromancer-death', 'can cast::Raise: Lesser Skeletal Warrior>cast::Raise: Lesser Skeletal Warrior!88.6');
CALL coa352nec_add('necromancer-rime', 'can cast::Raise: Greater Skeletal Warrior>cast::Raise: Greater Skeletal Warrior!88.6');
CALL coa352nec_add('necromancer-rime', 'can cast::Raise: Lesser Skeletal Warrior>cast::Raise: Lesser Skeletal Warrior!88.6');

-- 3. The raises that would dismiss the warrior: only while nothing stands.
CALL coa352nec_set('necromancer-death', 'can cast::Raise: Abomination>cast::Raise: Abomination!30',
                   'coa summon missing>cast::Raise: Abomination!30');
CALL coa352nec_set('necromancer-rime', 'can cast::Raise: Crypt Fiend>cast::Raise: Crypt Fiend!2',
                   'coa summon missing>cast::Raise: Crypt Fiend!2');

DROP PROCEDURE IF EXISTS coa352nec_set;
DROP PROCEDURE IF EXISTS coa352nec_add;
