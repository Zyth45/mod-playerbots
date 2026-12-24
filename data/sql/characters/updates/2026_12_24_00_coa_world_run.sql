-- CoA World: one row per simulated dungeon, battleground or evening raid (DungeonSim, BgSim, RaidSim), for the CoA Dashboard.
-- No name nor guid; the server deletes the rows older than 30 days.
CREATE TABLE IF NOT EXISTS `coa_world_run` (
  `id` BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
  `at` INT UNSIGNED NOT NULL,            -- end, unix time (raid: start)
  `kind` TINYINT UNSIGNED NOT NULL,      -- 1 simulated dungeon, 2 simulated battleground, 3 evening raid
  `map` SMALLINT UNSIGNED NOT NULL,
  `level_min` TINYINT UNSIGNED NOT NULL, -- dungeon: the group's mean level in both
  `level_max` TINYINT UNSIGNED NOT NULL,
  `tier` TINYINT UNSIGNED NOT NULL,      -- 0 normal, 1 heroic, 2 mythic; battleground: 0
  `alliance` TINYINT UNSIGNED NOT NULL,  -- bots of each side; dungeon: the other side at 0
  `horde` TINYINT UNSIGNED NOT NULL,
  `winner` TINYINT UNSIGNED NOT NULL,    -- 1 Alliance, 2 Horde; dungeon: 0
  `duration` INT UNSIGNED NOT NULL,      -- seconds
  `bosses` TINYINT UNSIGNED NOT NULL,    -- battleground: 0
  `items` SMALLINT UNSIGNED NOT NULL,    -- battleground: 0
  `honor` INT UNSIGNED NOT NULL,         -- all bots together; dungeon: 0
  `group_no` TINYINT UNSIGNED NOT NULL DEFAULT 0,  -- raid: 1, 2... of its side that evening; others: 0
  PRIMARY KEY (`id`),
  KEY `kind_at` (`kind`, `at`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
