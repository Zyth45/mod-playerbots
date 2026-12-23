-- CoA World: when each random bot last bought a piece for arena points (AiPlayerbot.CoaWorld.Pvp.ArenaShopPiecesPerWeek).
-- guid 0: when the shop started on this realm. The server deletes the other rows after a week.
CREATE TABLE IF NOT EXISTS `coa_world_arena_shop` (
  `guid` INT UNSIGNED NOT NULL,
  `at` INT UNSIGNED NOT NULL,            -- unix time
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
