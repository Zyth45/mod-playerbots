-- CoA Bots 3.5.3: the Starcaller Moon Priest (healer) ran out of mana all dungeon long (player report, 17/12:
-- about 3000 mana, 600 to 700 gone every one to two seconds, in combat only).
-- Default rotation only (owner 0). Rows are chosen by their CONTENT (name + owner 0 + action_line), never by id or idx.
-- Re-runnable: once applied it changes nothing. Rows with owner <> 0 are never touched.
-- Rotations are cached per process (CustomStrategy::actionLinesCache): the change shows after a restart.
--
-- CoA client data: Huntress Shot (680586-680589) "Drains 20% Maximum Mana" (805553), 2 s cast: 600 to 700 mana a
-- shot at that level, the drain of the report. It was the filler at priority 80 ("can cast"), so the Moon Priest
-- fired it whenever nothing else was due. Road to De Other Side, same group, level 43 Moon Priest, first 800 s:
-- 48 Huntress Shots (9.6 full mana bars) against 3 Hand of Elune; the group waited 70 s for her mana; 83% of her
-- healing was overheal. Huntress Shot now needs more than AiPlayerbot.HighMana (65%) of her mana ("enough mana"):
-- its stars still feed Lunar Lance and Aspect of the Goddess, and the mana under that is kept for the heals.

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

CALL coa353mp_set('starcaller-moon-priest', 'can cast::Huntress Shot>cast::Huntress Shot!80',
                  'enough mana>cast::Huntress Shot!80');

DROP PROCEDURE IF EXISTS coa353mp_set;
