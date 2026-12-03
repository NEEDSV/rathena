-- Staging candidate. Run only in the isolated game database until storage hooks are approved.
-- Receipt insertion belongs inside the native writer's transaction for the corresponding save.
CREATE DATABASE IF NOT EXISTS need_donation_native CHARACTER SET ascii COLLATE ascii_bin;
CREATE TABLE IF NOT EXISTS need_donation_native.control (
    id TINYINT UNSIGNED PRIMARY KEY CHECK(id=1),
    enabled TINYINT UNSIGNED NOT NULL DEFAULT 0 CHECK(enabled IN (0,1))
) ENGINE=InnoDB;
INSERT IGNORE INTO need_donation_native.control VALUES (1,0);
CREATE TABLE IF NOT EXISTS need_donation_native.receipt (
    claim_id VARCHAR(80) PRIMARY KEY,
    receipt_id VARCHAR(80) NOT NULL UNIQUE,
    account_id INT UNSIGNED NOT NULL,
    char_id INT UNSIGNED NOT NULL,
    kind ENUM('cash','zeny','egg','gum','mileage') NOT NULL,
    item_id INT UNSIGNED,
    quantity BIGINT NOT NULL CHECK(quantity>0),
    before_balance BIGINT,
    after_balance BIGINT,
    created_at TIMESTAMP(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
    CHECK ((kind NOT IN ('zeny','cash') AND item_id IS NOT NULL
            AND before_balance IS NULL AND after_balance IS NULL) OR
           (kind IN ('zeny','cash') AND item_id IS NULL
            AND before_balance IS NOT NULL AND after_balance IS NOT NULL
            AND before_balance>=0 AND after_balance>=before_balance AND after_balance-before_balance=quantity))
) ENGINE=InnoDB;
