-- IA MIND+ (3.4.2-g): "brb" leaves the bank's fallback lines (wh_fallback), English (locale 0) and French (locale 2).
-- A test of 02/12: a French line whose model answer a filter refused got "brb" from the bank, a line
-- that answers nothing. Named after zz_coa_live_3_0_36.sql, which inserts it, so it runs after it. Idempotent: a
-- second run deletes nothing. No other line or table changes.
DELETE FROM `playerbots_coa_live_lines`
WHERE `situation` = 'wh_fallback' AND `locale` IN (0, 2) AND `text` = 'brb';
