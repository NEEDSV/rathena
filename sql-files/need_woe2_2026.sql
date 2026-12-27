-- NEED WoE 2.0 test season (weekly siege of one castle out of six, participation rewards)
--
-- New objects only. Nothing here alters or drops an existing table.
-- Scripts: npc/NEED/woe/*.txt. C++: src/map/need_woe.cpp.
-- Apply on the TEST database first. Never run on the live database without an approved release step.
-- Rollback: need_woe_enable: no, then keep the tables (they are the payment audit). Drop them only
-- when no reward is owed any more: SELECT COUNT(*) FROM need_woe_round WHERE state=2 AND (cash_paid_at=0 OR box_paid_at=0);

-- One row per account, siege date (KST) and reward number. It is the running progress (state 0) and the
-- reward entitlement (state 2) in one. Time in the castle adds up over breaks; every 4 minutes are one reward. What was really paid is decided by the account variable
-- #NEED_WOE_P0..7, which is saved together with #CASHPOINTS; *_paid_at only mirrors it.
CREATE TABLE IF NOT EXISTS `need_woe_round` (
  `siege_date` int unsigned NOT NULL COMMENT 'yyyymmdd KST',
  `interval_no` tinyint unsigned NOT NULL COMMENT 'number of the reward, 1..15',
  `account_id` int unsigned NOT NULL,
  `char_id` int unsigned NOT NULL DEFAULT 0,
  `guild_id` int unsigned NOT NULL DEFAULT 0,
  `stay_ms` int unsigned NOT NULL DEFAULT 0,
  `zone_ms` int unsigned NOT NULL DEFAULT 0,
  `contrib` tinyint unsigned NOT NULL DEFAULT 0 COMMENT '1 combat 2 support 4 facility 8 repair',
  `confirm` tinyint unsigned NOT NULL DEFAULT 0 COMMENT '1 asked 2 done 3 missed 4 cancelled 5 superseded',
  `confirm_deadline` bigint NOT NULL DEFAULT 0,
  `state` tinyint unsigned NOT NULL DEFAULT 0 COMMENT '0 collecting 1 siege over, not enough 2 entitled',
  `reason` tinyint unsigned NOT NULL DEFAULT 0 COMMENT '1 guild 2 stay 3 contribution 4 defense check 5 same IP as a rewarded account',
  `cash` int unsigned NOT NULL DEFAULT 0,
  `box_item` int unsigned NOT NULL DEFAULT 0,
  `box_amount` int unsigned NOT NULL DEFAULT 0,
  `settled_at` bigint NOT NULL DEFAULT 0,
  `cash_paid_at` bigint NOT NULL DEFAULT 0,
  `box_paid_at` bigint NOT NULL DEFAULT 0,
  `updated_at` bigint NOT NULL DEFAULT 0,
  PRIMARY KEY (`siege_date`,`interval_no`,`account_id`),
  KEY `account` (`account_id`,`state`,`siege_date`),
  KEY `open_rows` (`state`,`siege_date`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- One client address is rewarded for one account per siege: the first account that earned a reward.
-- Accounts in the shared family list (@needfamily, need_summer_attendance_family_* event_id 0) are exempt.
CREATE TABLE IF NOT EXISTS `need_woe_ip` (
  `siege_date` int unsigned NOT NULL COMMENT 'yyyymmdd KST',
  `ip` varchar(15) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL,
  `account_id` int unsigned NOT NULL,
  PRIMARY KEY (`siege_date`,`ip`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Castle of the week: one row per siege date. A castle with started_at > 0 is not drawn again
-- until every castle of the list was used once in the same cycle_no (6 castles = 6 weeks).
CREATE TABLE IF NOT EXISTS `need_woe_rotation` (
  `siege_date` int unsigned NOT NULL COMMENT 'yyyymmdd KST',
  `cycle_no` int unsigned NOT NULL DEFAULT 1,
  `map` varchar(11) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL,
  `picked_at` bigint NOT NULL DEFAULT 0,
  `started_at` bigint NOT NULL DEFAULT 0 COMMENT '0 = drawn, the siege did not run',
  PRIMARY KEY (`siege_date`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Box openings (item_id = unique material, 0 = none) and crafting.
CREATE TABLE IF NOT EXISTS `need_woe_log` (
  `id` bigint unsigned NOT NULL AUTO_INCREMENT,
  `time` datetime NOT NULL DEFAULT CURRENT_TIMESTAMP,
  `epoch` bigint NOT NULL DEFAULT 0,
  `account_id` int unsigned NOT NULL DEFAULT 0,
  `char_id` int unsigned NOT NULL DEFAULT 0,
  `guild_id` int unsigned NOT NULL DEFAULT 0,
  `ip` varchar(45) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL DEFAULT '',
  `action` varchar(24) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL,
  `item_id` int unsigned NOT NULL DEFAULT 0,
  `amount` int NOT NULL DEFAULT 0,
  `zeny` bigint NOT NULL DEFAULT 0,
  `detail` varchar(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`id`),
  KEY `account_time` (`account_id`,`time`),
  KEY `action_time` (`action`,`time`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
