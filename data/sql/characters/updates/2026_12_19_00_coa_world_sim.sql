-- CoA World (3.5.3): the evening raids' week locks and the level 60 dungeon runs of the day, kept across a restart.
-- The module also creates them if missing (CoaWorldRaidSim.cpp, CoaWorldDungeonSim.cpp).
CREATE TABLE IF NOT EXISTS `coa_world_raid_sim` (
  `guid` INT UNSIGNED NOT NULL,                   -- the bot (0: the raid's own row, `day` it last ran)
  `map` INT UNSIGNED NOT NULL,                    -- 409 Molten Core, 309 Zul'Gurub
  `week` INT NOT NULL,                            -- raid week (from Monday) of the bot's last raid
  `day` INT NOT NULL,                             -- the evening's day
  `team` TINYINT UNSIGNED NOT NULL DEFAULT 0,     -- 0 Alliance, 1 Horde
  PRIMARY KEY (`guid`, `map`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `coa_world_sim_daily` (
  `guid` INT UNSIGNED NOT NULL,                   -- the level 60 bot
  `day` INT NOT NULL,                             -- the realm's day
  `runs` INT UNSIGNED NOT NULL,                   -- simulated dungeon runs that day
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- A coa_world_raid_sim made by the first evening raids (19/12 test builds) has no `team`: added if missing.
SET @coa_team := (SELECT COUNT(*) FROM INFORMATION_SCHEMA.COLUMNS WHERE TABLE_SCHEMA = DATABASE()
  AND TABLE_NAME = 'coa_world_raid_sim' AND COLUMN_NAME = 'team');
SET @coa_sql := IF(@coa_team = 0,
  'ALTER TABLE `coa_world_raid_sim` ADD COLUMN `team` TINYINT UNSIGNED NOT NULL DEFAULT 0', 'SELECT 1');
PREPARE coa_stmt FROM @coa_sql;
EXECUTE coa_stmt;
DEALLOCATE PREPARE coa_stmt;
