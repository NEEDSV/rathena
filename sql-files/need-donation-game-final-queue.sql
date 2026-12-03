-- Apply with the target game schema selected. The deployment gate remains disabled.
CREATE TABLE IF NOT EXISTS need_donation_native.request (
  id CHAR(32) CHARACTER SET ascii COLLATE ascii_bin PRIMARY KEY,
  account_id INT UNSIGNED NOT NULL,
  char_id INT UNSIGNED NOT NULL,
  kind ENUM('status','cash','zeny','egg','gum','mileage') NOT NULL,
  requested BIGINT NOT NULL,
  selected_item INT UNSIGNED NOT NULL DEFAULT 0,
  milestone BIGINT NOT NULL DEFAULT 0,
  live_balance BIGINT NOT NULL,
  capacity INT UNSIGNED NOT NULL,
  grant_amount INT UNSIGNED NOT NULL DEFAULT 0,
  grant_item INT UNSIGNED NOT NULL DEFAULT 0,
  state ENUM('requested','offered','armed','saved','refused','closed') NOT NULL DEFAULT 'requested',
  created_at DATETIME(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
  deadline DATETIME(6) NOT NULL DEFAULT (CURRENT_TIMESTAMP(6) + INTERVAL 30 SECOND),
  inventory_sha CHAR(64) CHARACTER SET ascii,
  stack_amount INT UNSIGNED NOT NULL DEFAULT 0,
  needs_guid BOOLEAN NOT NULL DEFAULT FALSE,
  status_text VARCHAR(512),
  armed_account INT UNSIGNED AS (IF(state='armed',account_id,NULL)) STORED,
  UNIQUE KEY one_armed_account(armed_account),
  KEY pending(state,deadline),
  KEY character_pending(account_id,char_id,state),
  CHECK (live_balance >= 0 AND capacity <= 2147483647 AND requested >= 0 AND milestone >= 0)
) ENGINE=InnoDB;

CREATE TABLE IF NOT EXISTS need_donation_native.choice (
  account_id INT UNSIGNED NOT NULL,
  tier BIGINT NOT NULL,
  item_id INT UNSIGNED NOT NULL,
  ko VARCHAR(160) CHARACTER SET utf8mb4 NOT NULL,
  en VARCHAR(160) CHARACTER SET utf8mb4 NOT NULL,
  PRIMARY KEY(account_id,tier,item_id)
) ENGINE=InnoDB;

DROP PROCEDURE IF EXISTS need_donation_apply_final;
DELIMITER //
CREATE PROCEDURE need_donation_apply_final(IN account_key INT UNSIGNED, IN character_key INT UNSIGNED, IN claim_key CHAR(32))
SQL SECURITY INVOKER
main: BEGIN
  DECLARE claim CHAR(32);
  DECLARE category VARCHAR(8);
  DECLARE qty, reward_item, stack_qty, counter_before, slots_used, slot_limit, stack_row INT UNSIGNED;
  DECLARE old_balance BIGINT;
  DECLARE actual_balance BIGINT;
  DECLARE expected_sha, actual_sha CHAR(64);
  DECLARE create_guid BOOLEAN;
  DECLARE result_guid BIGINT UNSIGNED DEFAULT 0;
  DECLARE EXIT HANDLER FOR SQLEXCEPTION
  BEGIN
    ROLLBACK;
    RESIGNAL;
  END;
  IF (SELECT COUNT(*) FROM information_schema.tables
        WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME IN ('char','inventory','acc_reg_num') AND ENGINE='InnoDB') <> 3
  THEN
    LEAVE main;
  END IF;
  START TRANSACTION;
  IF NOT EXISTS (SELECT 1 FROM need_donation_native.control WHERE id=1 AND enabled=1 FOR UPDATE) THEN
    ROLLBACK;
    LEAVE main;
  END IF;
  SELECT id INTO claim FROM need_donation_native.request
    WHERE id=claim_key AND account_id=account_key AND char_id=character_key AND state='armed' FOR UPDATE;
  IF claim IS NULL THEN
    ROLLBACK;
    LEAVE main;
  END IF;
  SELECT kind,grant_amount,grant_item,live_balance,inventory_sha,stack_amount,needs_guid
    INTO category,qty,reward_item,old_balance,expected_sha,stack_qty,create_guid
    FROM need_donation_native.request WHERE id=claim;
  SELECT `zeny`,`inventory_slots`,`uniqueitem_counter` INTO actual_balance,slot_limit,counter_before
    FROM `char` WHERE char_id=character_key AND account_id=account_key AND online=1 FOR UPDATE;
  IF slot_limit IS NULL OR qty=0 OR NOT EXISTS (
    SELECT 1 FROM need_donation_native.request WHERE id=claim AND deadline>=NOW(6)
  ) THEN
    UPDATE need_donation_native.request SET state='refused' WHERE id=claim;
    COMMIT;
    LEAVE main;
  END IF;
  IF category IN ('cash','zeny') THEN
    IF category='cash' THEN
      SET actual_balance=0;
      SELECT `value` INTO actual_balance FROM acc_reg_num WHERE account_id=account_key AND `key`='#CASHPOINTS' AND `index`=0 FOR UPDATE;
    END IF;
    IF actual_balance<>old_balance OR actual_balance<0 OR qty>2147483647-actual_balance THEN
      UPDATE need_donation_native.request SET state='refused' WHERE id=claim;
      COMMIT;
      LEAVE main;
    END IF;
    IF category='zeny' THEN
      UPDATE `char` SET zeny=old_balance+qty WHERE char_id=character_key;
    ELSE
      INSERT INTO acc_reg_num (account_id,`key`,`index`,`value`) VALUES(account_key,'#CASHPOINTS',0,old_balance+qty)
        ON DUPLICATE KEY UPDATE `value`=VALUES(`value`);
    END IF;
  ELSE
    SELECT COUNT(*),SHA2(COALESCE(GROUP_CONCAT(row_data ORDER BY BINARY row_data SEPARATOR '|'),''),256)
      INTO slots_used,actual_sha FROM (
        SELECT CONCAT_WS(',',nameid,amount,equip,bound,expire_time,unique_id,card0,card1,card2,card3) AS row_data
        FROM inventory WHERE char_id=character_key
      ) AS projected;
    IF expected_sha IS NULL OR actual_sha<>expected_sha OR reward_item=0 OR qty>30000
      OR (stack_qty=0 AND slots_used>=slot_limit)
      OR (create_guid AND (stack_qty<>0 OR counter_before=4294967295))
    THEN
      UPDATE need_donation_native.request SET state='refused' WHERE id=claim;
      COMMIT;
      LEAVE main;
    END IF;
    IF stack_qty>0 THEN
      SELECT id INTO stack_row FROM inventory WHERE char_id=character_key AND nameid=reward_item
        AND amount=stack_qty AND bound=0 AND expire_time=0 AND unique_id=0
        AND card0=0 AND card1=0 AND card2=0 AND card3=0 ORDER BY id LIMIT 1 FOR UPDATE;
      IF stack_row IS NULL OR qty>30000-stack_qty THEN
        UPDATE need_donation_native.request SET state='refused' WHERE id=claim;
        COMMIT;
        LEAVE main;
      END IF;
      UPDATE inventory SET amount=stack_qty+qty WHERE id=stack_row;
    ELSE
      IF create_guid THEN
        SET result_guid=(CAST(character_key AS UNSIGNED) << 32) | counter_before;
        UPDATE `char` SET uniqueitem_counter=counter_before+1 WHERE char_id=character_key;
      END IF;
      INSERT INTO inventory(char_id,nameid,amount,identify,unique_id) VALUES(character_key,reward_item,qty,1,result_guid);
    END IF;
  END IF;
  INSERT INTO need_donation_native.receipt(claim_id,receipt_id,account_id,char_id,kind,item_id,quantity,before_balance,after_balance)
    VALUES(claim,claim,account_key,character_key,category,NULLIF(reward_item,0),qty,
           IF(category IN ('cash','zeny'),old_balance,NULL),IF(category IN ('cash','zeny'),old_balance+qty,NULL));
  UPDATE need_donation_native.request SET state='saved' WHERE id=claim AND state='armed';
  COMMIT;
END//
DELIMITER ;
