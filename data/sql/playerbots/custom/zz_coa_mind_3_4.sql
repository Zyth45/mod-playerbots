-- IA MIND+ (3.4, AiPlayerbot.CoaMind.*): what a random bot remembers of a real player, 30 days by default
-- (AiPlayerbot.CoaMind.MemoryDays). Written by the server only; erased by ".mind forget", ".coamind forget" and the
-- purge. A new table: nothing else changes.
CREATE TABLE IF NOT EXISTS `playerbots_coa_mind_memory` (
  `bot` INT UNSIGNED NOT NULL COMMENT 'characters.guid of the bot',
  `player` INT UNSIGNED NOT NULL COMMENT 'characters.guid of the player',
  `met` SMALLINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'conversations',
  `last` INT UNSIGNED NOT NULL COMMENT 'unix time of the last one',
  `summary` VARCHAR(255) NOT NULL DEFAULT '',
  `facts` VARCHAR(600) NOT NULL DEFAULT '[]' COMMENT 'JSON list, 5 at most',
  `events` VARCHAR(600) NOT NULL DEFAULT '[]' COMMENT 'JSON list "key:detail" of shared moments noted by the game, 5 at most',
  PRIMARY KEY (`bot`, `player`),
  KEY `k_player` (`player`),
  KEY `k_last` (`last`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
