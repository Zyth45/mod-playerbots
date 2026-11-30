-- IA Legends (3.4.1, AiPlayerbot.CoaMind.Legends): the heroes of the realm the IA MIND+ bots know. A player who names
-- one to a bot gets its praise, from the legend's short story. The dashboard's page edits the list: an edited or a
-- deleted legend (state 'edited' / 'deleted', a deleted row is kept) is never written over by an update; an update
-- writes shipped_* always (the dashboard's "restore the shipped text") and name/aliases/topo only while the row is
-- still 'shipped'. A legend the players add has state 'edited' and shipped_* NULL. A new table: nothing else changes.
CREATE TABLE IF NOT EXISTS `playerbots_coa_mind_legends` (
  `slug` VARCHAR(48) NOT NULL COMMENT 'stable id, ASCII lower case',
  `name` VARCHAR(32) NOT NULL,
  `aliases` VARCHAR(160) NOT NULL DEFAULT '' COMMENT 'joined by |',
  `topo` VARCHAR(300) NOT NULL DEFAULT '',
  `state` ENUM('shipped','edited','deleted') NOT NULL DEFAULT 'shipped',
  `shipped_name` VARCHAR(32) NULL DEFAULT NULL,
  `shipped_aliases` VARCHAR(160) NULL DEFAULT NULL,
  `shipped_topo` VARCHAR(300) NULL DEFAULT NULL,
  `updated_at` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`slug`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Test entries only (fictional): the realm's real legends come in a later file, once each of them agreed.
INSERT INTO `playerbots_coa_mind_legends`
  (`slug`, `name`, `aliases`, `topo`, `state`, `shipped_name`, `shipped_aliases`, `shipped_topo`, `updated_at`) VALUES
('test-legend-one', 'Test Legend One', 'TL1', 'A test hero: held the gate of a test keep alone for a whole night, and never asked for thanks.', 'shipped', 'Test Legend One', 'TL1', 'A test hero: held the gate of a test keep alone for a whole night, and never asked for thanks.', UNIX_TIMESTAMP()),
('test-legend-two', 'Test Legend Two', 'TL2', 'A test healer: kept a whole test raid standing through the longest fight anyone remembers.', 'shipped', 'Test Legend Two', 'TL2', 'A test healer: kept a whole test raid standing through the longest fight anyone remembers.', UNIX_TIMESTAMP()),
('test-legend-three', 'Test Legend Three', 'TL3', 'A test explorer: mapped every test cave of the south and shared the maps with everyone.', 'shipped', 'Test Legend Three', 'TL3', 'A test explorer: mapped every test cave of the south and shared the maps with everyone.', UNIX_TIMESTAMP())
ON DUPLICATE KEY UPDATE
  `name` = IF(`state` = 'shipped', VALUES(`name`), `name`),
  `aliases` = IF(`state` = 'shipped', VALUES(`aliases`), `aliases`),
  `topo` = IF(`state` = 'shipped', VALUES(`topo`), `topo`),
  `updated_at` = IF(`state` = 'shipped', VALUES(`updated_at`), `updated_at`),
  `shipped_name` = VALUES(`shipped_name`),
  `shipped_aliases` = VALUES(`shipped_aliases`),
  `shipped_topo` = VALUES(`shipped_topo`);
