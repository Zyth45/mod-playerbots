-- CoA 3.7: what a bot tells its group when the core turns it away from a dungeon (AccountInstancesPerHour).
DELETE FROM `ai_playerbot_texts` WHERE `name` = 'coa_dungeon_limit';
INSERT INTO `ai_playerbot_texts` (`name`, `text`, `say_type`, `reply_type`, `text_loc2`, `text_loc3`) VALUES
    ('coa_dungeon_limit', 'I cannot come in: I have entered too many dungeons this hour.', 0, 0,
     'Je ne peux pas entrer : j\'ai fait trop de donjons cette heure-ci.',
     'Ich komme nicht hinein: Ich habe in dieser Stunde zu viele Dungeons betreten.');
