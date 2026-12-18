-- NEED Winter Festival 2026 (2026-12-19 04:00 KST ~ 2027-01-30 04:00 KST, claim only until 2027-02-06 04:00 KST)
--
-- New objects only. Nothing here alters or drops an existing table.
-- Prerequisites (existing, unchanged, reused with event_id 202612):
--   need_chuseok_exchange_limit  (sql-files/need_chuseok_exchange.sql)  account / IP once-and-limit counters
--   need_summer_attendance_family_group / _member (event_id 0 = global family list, @needfamily)
-- Scripts: npc/NEED/winter/*.txt. C++: src/map/need_winter.cpp (event log, hunt drops).
-- Keep the core payout / audit rows at least 90 days after the final close (cleanup allowed after 2027-05-07).
-- Apply on the TEST database first. Never run on the live database without an approved release step.

-- One event log for every winter grant, spend, failure and GM action (P-5 C: plus the existing picklog).
CREATE TABLE IF NOT EXISTS `need_winter_event_log` (
  `id` bigint unsigned NOT NULL AUTO_INCREMENT,
  `time` datetime NOT NULL DEFAULT CURRENT_TIMESTAMP,
  `epoch` int unsigned NOT NULL DEFAULT 0,
  `account_id` int unsigned NOT NULL DEFAULT 0,
  `char_id` int unsigned NOT NULL DEFAULT 0,
  `ip` varchar(45) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL DEFAULT '',
  `action` varchar(24) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL,
  `source` varchar(24) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL,
  `item_id` int unsigned NOT NULL DEFAULT 0,
  `amount` int NOT NULL DEFAULT 0,
  `cash` int NOT NULL DEFAULT 0,
  `zeny` bigint NOT NULL DEFAULT 0,
  `map` varchar(32) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL DEFAULT '',
  `reference_id` varchar(64) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL DEFAULT '',
  `detail` varchar(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`id`),
  KEY `account_time` (`account_id`,`time`),
  KEY `source_time` (`source`,`time`),
  KEY `reference` (`reference_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Tree contributions: one row per account and event week (0..5). account_id 0 = whole server.
-- Personal total = SUM over the account's rows, server total = SUM over account 0.
CREATE TABLE IF NOT EXISTS `need_winter_contrib` (
  `account_id` int unsigned NOT NULL,
  `week` tinyint unsigned NOT NULL,
  `amount` int unsigned NOT NULL DEFAULT 0,
  `updated_at` datetime NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
  PRIMARY KEY (`account_id`,`week`)
) ENGINE=InnoDB;

-- First achievement of a community stage (once): scope G = whole event (week 0), W = weekly.
CREATE TABLE IF NOT EXISTS `need_winter_milestone` (
  `scope` char(1) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL,
  `week` tinyint unsigned NOT NULL,
  `stage` tinyint unsigned NOT NULL,
  `achieved_epoch` int unsigned NOT NULL,
  `total_at` int unsigned NOT NULL,
  `goal_at` int unsigned NOT NULL,
  PRIMARY KEY (`scope`,`week`,`stage`)
) ENGINE=InnoDB;

-- Community burning queue (D-11/D-12): FIFO, one runs at a time, paused during special periods.
-- state Q queued / R running (ends_epoch valid) / P paused (remaining_sec valid) / D done / C cancelled
CREATE TABLE IF NOT EXISTS `need_winter_burn` (
  `id` int unsigned NOT NULL AUTO_INCREMENT,
  `stage` tinyint unsigned NOT NULL,
  `exp_pct` tinyint unsigned NOT NULL,
  `drop_pct` tinyint unsigned NOT NULL,
  `duration_sec` int unsigned NOT NULL,
  `remaining_sec` int unsigned NOT NULL,
  `state` char(1) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL DEFAULT 'Q',
  `created_epoch` int unsigned NOT NULL,
  `started_epoch` int unsigned NOT NULL DEFAULT 0,
  `ends_epoch` int unsigned NOT NULL DEFAULT 0,
  `finished_epoch` int unsigned NOT NULL DEFAULT 0,
  `note` varchar(64) NOT NULL DEFAULT '',
  PRIMARY KEY (`id`),
  UNIQUE KEY `stage` (`stage`)
) ENGINE=InnoDB;

-- Boss order of a boss day (decided once at 04:00 or first use, never redrawn): e.g. '213'.
CREATE TABLE IF NOT EXISTS `need_winter_boss_day` (
  `day` int unsigned NOT NULL,
  `boss_order` char(3) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL,
  `created_epoch` int unsigned NOT NULL,
  PRIMARY KEY (`day`)
) ENGINE=InnoDB;

-- One boss round (round_key = day * 10 + slot, slot 1 13:00 / 2 20:00 / 3 23:00).
-- state O open (entry) / F fighting / K killed / X failed / C cancelled
CREATE TABLE IF NOT EXISTS `need_winter_boss_round` (
  `round_key` int unsigned NOT NULL,
  `day` int unsigned NOT NULL,
  `slot` tinyint unsigned NOT NULL,
  `boss` tinyint unsigned NOT NULL,
  `state` char(1) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL DEFAULT 'O',
  `entrants` smallint unsigned NOT NULL DEFAULT 0,
  `effective` smallint unsigned NOT NULL DEFAULT 0,
  `max_hp` int unsigned NOT NULL DEFAULT 0,
  `open_epoch` int unsigned NOT NULL DEFAULT 0,
  `fight_epoch` int unsigned NOT NULL DEFAULT 0,
  `end_epoch` int unsigned NOT NULL DEFAULT 0,
  `eligible` smallint unsigned NOT NULL DEFAULT 0,
  `note` varchar(64) NOT NULL DEFAULT '',
  PRIMARY KEY (`round_key`)
) ENGINE=InnoDB;

-- Boss participants. eligible 1 = qualified (D-18), seq = daily reward order 1..3 (decided at settlement),
-- rewarded 1 = paid (set by one UPDATE ... WHERE rewarded=0 before the items are given).
CREATE TABLE IF NOT EXISTS `need_winter_boss_part` (
  `round_key` int unsigned NOT NULL,
  `char_id` int unsigned NOT NULL,
  `account_id` int unsigned NOT NULL,
  `ip` varchar(45) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL,
  `family` int unsigned NOT NULL DEFAULT 0,
  `day` int unsigned NOT NULL,
  `entered_epoch` int unsigned NOT NULL,
  `damage` bigint unsigned NOT NULL DEFAULT 0,
  `active_sec` int unsigned NOT NULL DEFAULT 0,
  `eligible` tinyint unsigned NOT NULL DEFAULT 0,
  `reason` varchar(32) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL DEFAULT '',
  `seq` tinyint unsigned NOT NULL DEFAULT 0,
  `rewarded` tinyint unsigned NOT NULL DEFAULT 0,
  `rewarded_epoch` int unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`round_key`,`char_id`),
  KEY `account_day` (`account_id`,`day`),
  KEY `ip_day` (`ip`,`day`)
) ENGINE=InnoDB;
