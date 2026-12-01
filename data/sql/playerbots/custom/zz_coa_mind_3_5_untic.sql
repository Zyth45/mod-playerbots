-- IA MIND (3.5): the bank's French "tranquille" (the probe of 01/12: the word in 7 answers of 19, the bank's and
-- the model's). The chat lines that said it now say something else; a guild, a group ad or a class line where the
-- word fits stays. A new file: zz_coa_live_3_0_36.sql is not touched. Runs after it (zz_coa_mind > zz_coa_live).

UPDATE `playerbots_coa_live_lines` SET `text` = 'ça va, je quête à mon rythme' WHERE `situation` = 'wh_howru' AND `locale` = 2 AND `text` = 'ça va, je quête tranquille';
UPDATE `playerbots_coa_live_lines` SET `text` = 'peinard, et toi ?' WHERE `situation` = 'wh_howru' AND `locale` = 2 AND `text` = 'tranquille, et toi ?';
UPDATE `playerbots_coa_live_lines` SET `text` = 'ça roule, merci' WHERE `situation` = 'wh_howru' AND `locale` = 2 AND `text` = 'tranquille, merci';
UPDATE `playerbots_coa_live_lines` SET `text` = 'allez, à plus' WHERE `situation` = 'wh_bye' AND `locale` = 2 AND `text` = 'tranquille, à plus';
UPDATE `playerbots_coa_live_lines` SET `text` = 'pas de souci, on attend' WHERE `situation` = 'player_afk' AND `locale` = 2 AND `text` = 'tranquille, on attend';
UPDATE `playerbots_coa_live_lines` SET `text` = 'run peinard' WHERE `situation` = 'dun_idle' AND `locale` = 2 AND `text` = 'run tranquille';
UPDATE `playerbots_coa_live_lines` SET `text` = 'voyage sans souci' WHERE `situation` = 'travel_arrive' AND `locale` = 2 AND `text` = 'voyage tranquille';
UPDATE `playerbots_coa_live_lines` SET `text` = 'coin calme hein' WHERE `situation` = 'fishing_idle' AND `locale` = 2 AND `text` = 'coin tranquille hein';
