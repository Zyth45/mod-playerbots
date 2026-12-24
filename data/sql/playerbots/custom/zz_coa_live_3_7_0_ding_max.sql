-- CoA 3.7 LIVE : le bot qui atteint le niveau maximum le dit à sa guilde avec ses propres phrases (guild_ding_max),
-- au lieu de celles des autres niveaux (« 60, one step closer »). Anglais, français, allemand.
-- Fichier publié = jamais modifié ; la version suivante va dans un NOUVEAU fichier. Rejouable.
-- Base acore_playerbots. Ne touche à aucune autre situation ni table.

DELETE FROM `playerbots_coa_live_lines` WHERE `situation` = 'guild_ding_max';
INSERT INTO `playerbots_coa_live_lines` (`situation`,`channel`,`locale`,`level_band`,`emote`,`text`,`w_lazy`,`w_quester`,`w_wanderer`,`w_trader`,`w_pvp`,`rare`) VALUES
('guild_ding_max',5,0,0,0,'%level! finally done leveling',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'ding %level!! that''s the last one',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'%level at last, now the real game starts',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'max level, woo!',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'%level! who needs one more for Scholomance?',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'no more xp bar for me, %level o/',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'%level! now for the pre raid gear',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'that''s it, %level. what a trip',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'ding %level! drinks are on me',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'%level! time to look at dungeons for real',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'finally %level, my feet hurt',10,10,10,10,10,0),
('guild_ding_max',5,0,0,0,'%level, thanks for all the help guys',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'%level ! enfin fini de monter',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'ding %level !! c''était le dernier',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'enfin %level, le vrai jeu commence',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'niveau max, youhou !',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'%level ! il manque quelqu''un pour Scholomance ?',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'plus de barre d''xp pour moi, %level o/',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'%level ! maintenant le stuff pré-raid',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'ça y est, %level. quel voyage',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'ding %level ! c''est ma tournée',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'%level ! on va pouvoir faire les donjons sérieusement',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'enfin %level, j''ai mal aux pieds',10,10,10,10,10,0),
('guild_ding_max',5,2,0,0,'%level, merci à tous pour l''aide',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'%level! endlich fertig mit leveln',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'ding %level!! das war das letzte level',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'endlich %level, jetzt gehts richtig los',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'max level, juhu!',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'%level! braucht wer noch einen für Scholomance?',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'keine xp leiste mehr für mich, %level o/',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'%level! jetzt kommt das pre raid gear',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'das wars, %level. was für eine reise',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'ding %level! die nächste runde geht auf mich',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'%level! jetzt mal richtig in die dungeons',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'endlich %level, mir tun die füße weh',10,10,10,10,10,0),
('guild_ding_max',5,3,0,0,'%level, danke euch allen für die hilfe',10,10,10,10,10,0);

DELETE FROM `playerbots_coa_live_rules` WHERE `situation` = 'guild_ding_max';
INSERT INTO `playerbots_coa_live_rules` (`situation`,`chance_pct`,`delay_min_ms`,`delay_max_ms`,`bot_cd_s`,`scope_cd_s`,`scope_per_10min`,`need_player`) VALUES
('guild_ding_max',100,1000,4000,600,30,8,1);
