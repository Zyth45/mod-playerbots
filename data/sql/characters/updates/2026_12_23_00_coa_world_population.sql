-- CoA World (3.7.0): new low level bots on a self-found realm (AiPlayerbot.CoaWorld.Population.Rerolls).
-- The module also creates both tables if missing, with Rerolls on only (CoaWorldPopulation.cpp).

-- The characters bots started on their own account.
CREATE TABLE IF NOT EXISTS `coa_world_population_reroll` (
  `guid` INT UNSIGNED NOT NULL,                   -- the new character
  `parent` INT UNSIGNED NOT NULL,                 -- the bot that started it
  `account` INT UNSIGNED NOT NULL,
  `at` INT UNSIGNED NOT NULL,                     -- unix time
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
  PRIMARY KEY (`at`, `level_min`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
