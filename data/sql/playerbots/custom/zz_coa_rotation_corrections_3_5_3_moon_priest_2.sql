-- CoA Bots 3.5.3 (2): the Starcaller Moon Priest (healer) gets her mana back with Moon Arrow.
-- Default rotation only (owner 0). Rows are chosen by their CONTENT (name + owner 0 + action_line), never by id or idx.
-- Re-runnable: once applied it changes nothing. Rows with owner <> 0 are never touched.
-- Rotations are cached per process (CustomStrategy::actionLinesCache): the change shows after a restart.
--
-- CoA client data: Moon Arrow (801972, ranks 803918-803925; rank 6, 803922, levels 38-44) costs 40 ENERGY, not mana,
-- 2 s cast at 30 yards, needs a bow, gun or crossbow, and restores a share of the maximum mana (804096, 804155).
-- It was the last filler (priority 3) and a "low mana" rule: on the Road bench (19/12, 3 runs, level 43-44 Moon
-- Priest) it brought 2.4 k mana a run against 17 k from her stars, while the group waited for her mana. It now goes
-- off whenever she has its 40 energy ("medium energy available", the bot's own GetPower(POWER_ENERGY) >= 40),
-- above her heavy attacks (Huntress Shot 80, Lunar Eclipse 79, Lunar Lance 78) and under every heal (82 and up).

DROP PROCEDURE IF EXISTS coa353mp_set;
DELIMITER $$
CREATE PROCEDURE coa353mp_set(IN p_name VARCHAR(255), IN p_old TEXT, IN p_new TEXT)
BEGIN
  IF NOT EXISTS (SELECT 1 FROM playerbots_custom_strategy WHERE owner = 0 AND name = p_name AND action_line = p_new) THEN
    UPDATE playerbots_custom_strategy SET action_line = p_new WHERE owner = 0 AND name = p_name AND action_line = p_old;
  ELSE
    DELETE FROM playerbots_custom_strategy WHERE owner = 0 AND name = p_name AND action_line = p_old;
  END IF;
END$$
DELIMITER ;

CALL coa353mp_set('starcaller-moon-priest', 'can cast::Moon Arrow>cast::Moon Arrow!3', 'medium energy available>cast::Moon Arrow!81');

DROP PROCEDURE IF EXISTS coa353mp_set;
