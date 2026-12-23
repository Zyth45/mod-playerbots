-- CoA World (3.7.0): new low level bots on a self-found realm (AiPlayerbot.CoaWorld.Population.Rerolls).
-- The module also creates the tables if missing, with Rerolls on only (CoaWorldPopulation.cpp).

-- The characters bots started on their own account.
CREATE TABLE IF NOT EXISTS `coa_world_population_reroll` (
  `guid` INT UNSIGNED NOT NULL,                   -- the new character
  `parent` INT UNSIGNED NOT NULL,                 -- the bot that started it (row of guid 0: 1 once the realm ran with the rerolls off)
  `account` INT UNSIGNED NOT NULL,
  `at` INT UNSIGNED NOT NULL,                     -- unix time (row of guid 0: the links with players last watched)
  `tied` TINYINT UNSIGNED NOT NULL DEFAULT 0,     -- 1: linked to a real player, now or before, never deleted
  `retired` INT UNSIGNED NOT NULL DEFAULT 0,      -- unix time it was deleted for a new one, 0: no
  `cleaned` TINYINT UNSIGNED NOT NULL DEFAULT 0,  -- 1: what was left under its guid is gone too
  `name` VARCHAR(12) NOT NULL DEFAULT '',         -- its name once deleted
  PRIMARY KEY (`guid`),
  KEY `account` (`account`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- The random bots by ten levels, one group of 7 rows an hour (dashboard).
CREATE TABLE IF NOT EXISTS `coa_world_population` (
  `at` INT UNSIGNED NOT NULL,                     -- unix time
  `level_min` TINYINT UNSIGNED NOT NULL,          -- 1 (1-9), 10 (10-19), ..., 50 (50-59), 60 (60 and above)
  `online` INT UNSIGNED NOT NULL,
  `offline` INT UNSIGNED NOT NULL,
  `made` INT UNSIGNED NOT NULL,                   -- characters made by rerolls so far, the same on the 7 rows
  `recycled` INT UNSIGNED NOT NULL DEFAULT 0,     -- of them, deleted for a new one so far, the same on the 7 rows
  PRIMARY KEY (`at`, `level_min`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- The names of the deleted ones, not given to a new bot for 180 days.
CREATE TABLE IF NOT EXISTS `coa_world_population_gone` (
  `name` VARCHAR(12) NOT NULL,
  `at` INT UNSIGNED NOT NULL,                     -- unix time
  PRIMARY KEY (`name`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
