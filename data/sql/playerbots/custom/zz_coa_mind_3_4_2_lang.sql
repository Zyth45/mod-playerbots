-- IA MIND+ (3.4.2): the language the bots speak to a player, as asked in game ("parle anglais", "speak english") or
-- set on the dashboard (a flag on an alt). One row per (player, bot):
--   player > 0, bot > 0: a whispered order, for that bot (a random bot);
--   player > 0, bot = 0: an order in a group, guild or say line, for every bot of that player;
--   player = 0, bot > 0: the bot's own language, whoever talks to it (the dashboard's flag on an alt; a whispered
--                        order to one's own alt writes it too).
-- An order comes first, then the line's own language, then AiPlayerbot.BotTextLocale (0 enUS, 2 frFR), then the
-- client's locale. `lang`: "en" or "fr" (more codes later; an unknown one is ignored). The server reads it again when
-- updated_at or a row changes (a minute at most, ".coamind reload" at once). A new table: nothing else changes.
-- Contract: D:\CoA-Commun\tmp\contrat-langue-342.md.
CREATE TABLE IF NOT EXISTS `playerbots_coa_mind_lang` (
  `player` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'characters.guid of the player; 0: anyone',
  `bot` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'characters.guid of the bot; 0: every bot of the player',
  `lang` VARCHAR(5) NOT NULL DEFAULT '' COMMENT 'en, fr',
  `updated_at` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`player`, `bot`),
  KEY `bot` (`bot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
