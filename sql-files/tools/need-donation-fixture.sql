-- Isolated test only. No procedure grants game inventory writes.
CREATE DATABASE IF NOT EXISTS need_donation_fixture CHARACTER SET ascii COLLATE ascii_bin;
CREATE TABLE IF NOT EXISTS need_donation_fixture.control (
    id TINYINT UNSIGNED PRIMARY KEY,enabled TINYINT UNSIGNED NOT NULL DEFAULT 0
) ENGINE=InnoDB;
INSERT IGNORE INTO need_donation_fixture.control(id) VALUES(1);
CREATE TABLE IF NOT EXISTS need_donation_fixture.choices (
    policy VARCHAR(32) NOT NULL,item_id INT UNSIGNED NOT NULL,max_per_claim TINYINT UNSIGNED NOT NULL,
    PRIMARY KEY(policy,item_id),CHECK(max_per_claim BETWEEN 1 AND 5)
) ENGINE=InnoDB;
CREATE TABLE IF NOT EXISTS need_donation_fixture.entitlements (
    transaction_id VARCHAR(80) PRIMARY KEY,account_id INT UNSIGNED NOT NULL,
    total TINYINT UNSIGNED NOT NULL,remaining TINYINT UNSIGNED NOT NULL,policy VARCHAR(32) NOT NULL,
    state ENUM('ready','frozen') NOT NULL,created BIGINT UNSIGNED NOT NULL,
    CHECK (remaining<=total AND total BETWEEN 1 AND 5),
    KEY account_ready(account_id,state,created)
) ENGINE=InnoDB;
CREATE TABLE IF NOT EXISTS need_donation_fixture.claims (
    id BIGINT UNSIGNED PRIMARY KEY AUTO_INCREMENT,
    transaction_id VARCHAR(80) NOT NULL,account_id INT UNSIGNED NOT NULL,char_id INT UNSIGNED NOT NULL,
    item_id INT UNSIGNED NOT NULL,quantity TINYINT UNSIGNED NOT NULL,unique_item BIGINT UNSIGNED NULL UNIQUE,
    state ENUM('reserved','awaiting_save','granted','rejected') NOT NULL,
    active_account INT UNSIGNED AS (IF(state IN ('reserved','awaiting_save'),account_id,NULL)) PERSISTENT UNIQUE,
    created BIGINT UNSIGNED NOT NULL,updated BIGINT UNSIGNED NOT NULL,
    CONSTRAINT donation_fixture_transaction FOREIGN KEY(transaction_id)
      REFERENCES need_donation_fixture.entitlements(transaction_id),
    CHECK(quantity BETWEEN 1 AND 5),
    KEY by_account(account_id,updated)
) ENGINE=InnoDB;
CREATE TABLE IF NOT EXISTS need_donation_fixture.claim_allocations (
    claim_id BIGINT UNSIGNED NOT NULL,transaction_id VARCHAR(80) NOT NULL,
    quantity TINYINT UNSIGNED NOT NULL,
    PRIMARY KEY(claim_id,transaction_id),
    KEY by_transaction(transaction_id,claim_id),
    CONSTRAINT donation_allocation_claim FOREIGN KEY(claim_id)
      REFERENCES need_donation_fixture.claims(id) ON DELETE CASCADE,
    CONSTRAINT donation_allocation_entitlement FOREIGN KEY(transaction_id)
      REFERENCES need_donation_fixture.entitlements(transaction_id),
    CHECK (quantity BETWEEN 1 AND 5)
) ENGINE=InnoDB;
CREATE TABLE IF NOT EXISTS need_donation_fixture.inventory_receipts (
    claim_id BIGINT UNSIGNED PRIMARY KEY,
    recorded BIGINT UNSIGNED NOT NULL,
    CONSTRAINT donation_receipt_claim FOREIGN KEY(claim_id)
      REFERENCES need_donation_fixture.claims(id) ON DELETE CASCADE
) ENGINE=InnoDB;
-- Stop the isolated map-server before migrating an older fixture ledger.
INSERT IGNORE INTO need_donation_fixture.claim_allocations(claim_id,transaction_id,quantity)
SELECT c.id,c.transaction_id,c.quantity FROM need_donation_fixture.claims c
WHERE NOT EXISTS (SELECT 1 FROM need_donation_fixture.claim_allocations a WHERE a.claim_id=c.id);

-- Install only on the dedicated 48938 fixture. Each receipt commits with the inventory row.
INSERT IGNORE INTO need_donation_fixture.inventory_receipts(claim_id,recorded)
SELECT c.id,UNIX_TIMESTAMP() FROM need_donation_fixture.claims c
JOIN need_m4_fixture.inventory i ON i.unique_id=c.unique_item AND i.char_id=c.char_id
    AND i.nameid=c.item_id AND i.amount=c.quantity
WHERE c.state IN ('reserved','awaiting_save')
  AND c.quantity=(SELECT SUM(a.quantity) FROM need_donation_fixture.claim_allocations a WHERE a.claim_id=c.id);

CREATE TRIGGER IF NOT EXISTS need_m4_fixture.need_donation_capture_insert
AFTER INSERT ON need_m4_fixture.inventory FOR EACH ROW
    INSERT INTO need_donation_fixture.inventory_receipts(claim_id,recorded)
    SELECT c.id,UNIX_TIMESTAMP() FROM need_donation_fixture.claims c
    WHERE NEW.unique_id >= 9223372036854775808 AND c.unique_item=NEW.unique_id
      AND c.char_id=NEW.char_id AND c.item_id=NEW.nameid AND c.quantity=NEW.amount
      AND c.state IN ('reserved','awaiting_save')
      AND c.quantity=(SELECT SUM(a.quantity) FROM need_donation_fixture.claim_allocations a WHERE a.claim_id=c.id)
    ON DUPLICATE KEY UPDATE claim_id=VALUES(claim_id);

CREATE TRIGGER IF NOT EXISTS need_m4_fixture.need_donation_capture_update
AFTER UPDATE ON need_m4_fixture.inventory FOR EACH ROW
    INSERT INTO need_donation_fixture.inventory_receipts(claim_id,recorded)
    SELECT c.id,UNIX_TIMESTAMP() FROM need_donation_fixture.claims c
    WHERE NEW.unique_id >= 9223372036854775808 AND c.unique_item=NEW.unique_id
      AND c.char_id=NEW.char_id AND c.item_id=NEW.nameid AND c.quantity=NEW.amount
      AND c.state IN ('reserved','awaiting_save')
      AND c.quantity=(SELECT SUM(a.quantity) FROM need_donation_fixture.claim_allocations a WHERE a.claim_id=c.id)
    ON DUPLICATE KEY UPDATE claim_id=VALUES(claim_id);
