-- IA MIND+ (3.5, AiPlayerbot.CoaMind.AltPersonality): the RP side of the player's alts. One row per alt: a mood
-- (grumpy, kind, joker, shy, proud, curious, stoic, cheerful), drawn by the server the first time the alt talks to its
-- player ('auto'), and up to 200 characters of the player's own words, written on the dashboard ('edited'). 'off': no
-- RP side. The server reads it again when updated_at or a row changes (a minute at most, ".coamind reload" at once).
-- A new table: nothing else changes. Contract: D:\CoA-Commun\tmp\contrat-alts-35.md.
CREATE TABLE IF NOT EXISTS `playerbots_coa_mind_alt_rp` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid of the alt',
  `account` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'characters.account: the owner, for the dashboard',
  `mood` VARCHAR(16) NOT NULL DEFAULT '' COMMENT 'one of the 8 moods, or empty',
  `text` VARCHAR(200) NOT NULL DEFAULT '' COMMENT 'the player''s words, any language',
  `state` ENUM('auto','edited','off') NOT NULL DEFAULT 'auto',
  `updated_at` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`guid`),
  KEY `account` (`account`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
