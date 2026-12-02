-- Run with char/map stopped. Substitute the configured char_db and inventory_db names if customized.
ALTER TABLE `char` ENGINE=InnoDB;
ALTER TABLE `inventory` ENGINE=InnoDB;

CREATE TABLE IF NOT EXISTS `need_vicious_mind_reroll` (
  `id` BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
  `token` CHAR(36) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  `created_at` TIMESTAMP(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
  `completed_at` TIMESTAMP(6) NULL DEFAULT NULL,
  `account_id` INT UNSIGNED NOT NULL,
  `char_id` INT UNSIGNED NOT NULL,
  `char_table` VARCHAR(63) NOT NULL,
  `inventory_table` VARCHAR(63) NOT NULL,
  `result` ENUM('prepared','success','rejected') NOT NULL DEFAULT 'prepared',
  `detail` TEXT NULL,
  PRIMARY KEY (`id`),
  UNIQUE KEY `operation_token` (`token`),
  KEY `char_history` (`char_id`,`id`)
) ENGINE=InnoDB;
