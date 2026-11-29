-- NEED daily quest linked-account guard (2026-11-30).
-- Adds the GM review table of the claims the guard refused. Safe to run twice.
-- Rollback: DROP TABLE `need_dq_link_block`; (only review rows are lost) and set
-- need_daily_quest_link_guard: no in conf/battle/need_daily_quest.conf to turn the guard off.
CREATE TABLE IF NOT EXISTS `need_dq_link_block` (
  `id` bigint unsigned NOT NULL AUTO_INCREMENT,
  `day_key` date NOT NULL,
  `account_id` int unsigned NOT NULL,
  `char_id` int unsigned NOT NULL,
  `tier` tinyint unsigned NOT NULL,
  `claim_ip` varbinary(16) NOT NULL,
  `linked_account_id` int unsigned NOT NULL,
  `shared_ip` varbinary(16) NOT NULL,
  `created_at` datetime NOT NULL DEFAULT CURRENT_TIMESTAMP,
  PRIMARY KEY (`id`),
  KEY `day_account` (`day_key`,`account_id`),
  KEY `linked` (`linked_account_id`)
) ENGINE=InnoDB;
