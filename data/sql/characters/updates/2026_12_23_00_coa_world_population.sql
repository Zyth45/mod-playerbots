-- CoA World (3.6.2): new low level bots on a self-found realm (AiPlayerbot.CoaWorld.Population).
-- The module also creates both tables if missing (CoaWorldPopulation.cpp).

-- The bot accounts made while the realm runs, ten characters each (their characters count for MaxBirths).
CREATE TABLE IF NOT EXISTS `coa_world_population_birth` (
  `account` INT UNSIGNED NOT NULL,
  `at` INT UNSIGNED NOT NULL,                     -- unix time
  PRIMARY KEY (`account`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- The random bots by ten levels, one group of 7 rows an hour (dashboard).
CREATE TABLE IF NOT EXISTS `coa_world_population` (
  `at` INT UNSIGNED NOT NULL,                     -- unix time
  `level_min` TINYINT UNSIGNED NOT NULL,          -- 1, 10, 20, 30, 40, 50, 60
  `online` INT UNSIGNED NOT NULL,
  `offline` INT UNSIGNED NOT NULL,
  `made` INT UNSIGNED NOT NULL,                   -- characters made by births so far, the same on the 7 rows
  PRIMARY KEY (`at`, `level_min`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
