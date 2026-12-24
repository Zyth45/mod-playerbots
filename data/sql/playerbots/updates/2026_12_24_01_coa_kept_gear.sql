-- CoA 3.7: the pieces a random bot bought at the honor or the reputation shop, kept when it changes between its PvP and
-- its PvE gear (CoaKeptGear). Empty at the first start: filled from the origins of the pieces already bought.
CREATE TABLE IF NOT EXISTS `playerbots_coa_kept_gear` (
    `item` INT UNSIGNED NOT NULL,
    `owner` INT UNSIGNED NOT NULL,
    `entry` INT UNSIGNED NOT NULL,
    PRIMARY KEY (`item`),
    KEY `owner` (`owner`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
