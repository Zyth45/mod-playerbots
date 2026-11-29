-- CoA Economy 3.3.2: the High-Risk reward's daily counts per account (issue #63). The module also creates it at start-up.
CREATE TABLE IF NOT EXISTS `coa_highrisk_reward` (
  `account` INT UNSIGNED NOT NULL,
  `day`     INT UNSIGNED NOT NULL,
  `kills`   INT UNSIGNED NOT NULL DEFAULT 0,
  `copper`  INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`account`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
