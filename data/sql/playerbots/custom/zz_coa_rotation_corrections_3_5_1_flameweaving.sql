-- CoA Bots 3.5.1: the Flameweaving Pyromancer (healer) put its ally shield on itself only (player report, 13/12).
-- Default rotation only (owner 0). Rows are chosen by their CONTENT (name + owner 0 + action_line), never by id or idx.
-- Re-runnable: once applied it changes nothing. Rows with owner <> 0 are never touched.
-- Rotations are cached per process (CustomStrategy::actionLinesCache): the change shows after a restart.
--
-- CoA client data: Inferno Barrier (504380) is an ally spell (TARGET_UNIT_TARGET_ALLY: absorb, and fire damage to
-- attackers, 30 s, 20 s cooldown); Phoenix Dive (706854) swoops to the target ally and shields the allies on its path.
-- Volcanic Shell (281060) is the one shield for the caster alone (TARGET_UNIT_CASTER): it stays as it is.
--
-- Why it landed on the Pyromancer itself:
--  - "can cast::Inferno Barrier>cast::Inferno Barrier!30": a "cast::" line of a friendly spell targets the bot itself,
--    and "can cast" fired it each time it was ready (every 20 s), so the cooldown was always spent on itself;
--  - "cast buff party::" picks the first group member WITHOUT the aura, healers before tanks and others: the healer
--    itself came first, whoever was hurt.
-- Our other ally shields (Void Shield, a priest's Power Word: Shield) go to the group member to heal: "cast heal party"
-- (the hurt member, not one that already carries the shield). Inferno Barrier and Phoenix Dive now do the same, and the
-- self filler becomes a shield on the member who is taking damage (medium health), ahead of the other medium heals.

DROP PROCEDURE IF EXISTS coa351fw_set;
DELIMITER $$
CREATE PROCEDURE coa351fw_set(IN p_name VARCHAR(255), IN p_old TEXT, IN p_new TEXT)
BEGIN
  IF NOT EXISTS (SELECT 1 FROM playerbots_custom_strategy WHERE owner = 0 AND name = p_name AND action_line = p_new) THEN
    UPDATE playerbots_custom_strategy SET action_line = p_new WHERE owner = 0 AND name = p_name AND action_line = p_old;
  ELSE
    DELETE FROM playerbots_custom_strategy WHERE owner = 0 AND name = p_name AND action_line = p_old;
  END IF;
END$$
DELIMITER ;

-- 1. Someone about to die: the shield on that member.
CALL coa351fw_set('pyromancer-flameweaving', 'party member critical health>cast buff party::Inferno Barrier!92',
                  'party member critical health>cast heal party::Inferno Barrier!92');

-- 2. A big spike: the shield, then the Phoenix, on the member who takes it.
CALL coa351fw_set('pyromancer-flameweaving', 'party member low health>cast buff party::Inferno Barrier!88',
                  'party member low health>cast heal party::Inferno Barrier!88');
CALL coa351fw_set('pyromancer-flameweaving', 'party member low health>cast buff party::Phoenix Dive!87',
                  'party member low health>cast heal party::Phoenix Dive!87');
CALL coa351fw_set('pyromancer-flameweaving', 'party member low health>cast::Phoenix Dive!87',
                  'party member low health>cast heal party::Phoenix Dive!87');

-- 3. The filler on itself becomes the shield on the member taking damage (the tank, most of the time).
CALL coa351fw_set('pyromancer-flameweaving', 'can cast::Inferno Barrier>cast::Inferno Barrier!30',
                  'party member medium health>cast heal party::Inferno Barrier!86.5');

DROP PROCEDURE IF EXISTS coa351fw_set;
