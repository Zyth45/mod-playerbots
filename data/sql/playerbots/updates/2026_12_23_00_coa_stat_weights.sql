-- CoA 3.6.2: the stat weights a player sets for one alt with the chat command "weights" (AiPlayerbot.CoaStatWeights.Enable),
-- per character and per specialization. spec: the CoA specialization id, or 1000 + the talent tab of a stock class.
-- stat: StatsType (src/Mgr/Item/StatsType.h).
CREATE TABLE IF NOT EXISTS `playerbots_coa_stat_weights` (
    `guid` INT UNSIGNED NOT NULL,
    `spec` SMALLINT UNSIGNED NOT NULL,
    `stat` TINYINT UNSIGNED NOT NULL,
    `weight` FLOAT NOT NULL,
    PRIMARY KEY (`guid`, `spec`, `stat`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DELETE FROM `ai_playerbot_texts` WHERE `name` IN
    ('coa_weights_show', 'coa_weights_off', 'coa_weights_unknown', 'coa_weights_value', 'coa_weights_reset', 'coa_weights_set',
     'coa_weights_notyours');
INSERT INTO `ai_playerbot_texts` (`name`, `text`, `say_type`, `reply_type`, `text_loc2`, `text_loc3`) VALUES
    ('coa_weights_show', 'My stat weights: %list (* set by you).', 0, 0,
     'Mes poids de stats : %list (* réglé par toi).',
     'Meine Wertegewichtung: %list (* von dir gesetzt).'),
    ('coa_weights_off', 'Setting stat weights is turned off on this server.', 0, 0,
     'Le réglage des poids de stats est coupé sur ce serveur.',
     'Das Einstellen der Wertegewichtung ist auf diesem Server ausgeschaltet.'),
    ('coa_weights_unknown', 'I do not know the stat "%stat". I know: %list.', 0, 0,
     'Je ne connais pas la stat « %stat ». Je connais : %list.',
     'Den Wert "%stat" kenne ich nicht. Ich kenne: %list.'),
    ('coa_weights_value', 'Give %stat a number from %min to %max, or "reset". Example: weights int 1.4 hit 0.9', 0, 0,
     'Donne à %stat un nombre de %min à %max, ou « reset ». Exemple : weights int 1.4 hit 0.9',
     'Gib %stat eine Zahl von %min bis %max oder "reset". Beispiel: weights int 1.4 hit 0.9'),
    ('coa_weights_reset', 'Back to the usual weights of my specialization.', 0, 0,
     'Je reprends les poids habituels de ma spécialisation.',
     'Ich nutze wieder die übliche Gewichtung meiner Spezialisierung.'),
    ('coa_weights_set', 'I will judge gear with these from now on, for this specialization.', 0, 0,
     'Je juge désormais l''équipement avec ces poids, pour cette spécialisation.',
     'Ab jetzt bewerte ich Ausrüstung damit, für diese Spezialisierung.'),
    ('coa_weights_notyours', 'Only my own player can set my stat weights.', 0, 0,
     'Seul mon propre joueur peut régler mes poids de stats.',
     'Nur mein eigener Spieler kann meine Wertegewichtung einstellen.');
