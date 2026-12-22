-- SPDX-License-Identifier: LicenseRef-MITNC-1.0
-- MySQL 8.0.22+. Use a dedicated database. This is not a migration from the old three tables.
-- UTC timestamps are Unix seconds. The owner occupies slot 11.
CREATE TABLE IF NOT EXISTS sl_users (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    nickname VARCHAR(24) NOT NULL,
    public_key CHAR(44) CHARACTER SET ascii COLLATE ascii_bin UNIQUE,
    recovery_hash CHAR(64) CHARACTER SET ascii COLLATE ascii_bin UNIQUE,
    status VARCHAR(12) NOT NULL CHECK (status IN ('adding','active','removed')),
    created_at BIGINT NOT NULL,
    updated_at BIGINT NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

CREATE TABLE IF NOT EXISTS sl_teams (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    name VARCHAR(24) NOT NULL,
    join_code CHAR(6) CHARACTER SET ascii COLLATE ascii_bin NOT NULL UNIQUE,
    owner_id BIGINT NOT NULL,
    gateway CHAR(44) CHARACTER SET ascii COLLATE ascii_bin NOT NULL UNIQUE,
    origin VARCHAR(255) NOT NULL,
    max_members INTEGER NOT NULL DEFAULT 7 CHECK (max_members BETWEEN 2 AND 7),
    status VARCHAR(10) NOT NULL DEFAULT 'open' CHECK (status IN ('open','closed')),
    created_at BIGINT NOT NULL,
    updated_at BIGINT NOT NULL,
    CHECK (join_code REGEXP '^[0-9]{6}$'),
    FOREIGN KEY (owner_id) REFERENCES sl_users(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

CREATE TABLE IF NOT EXISTS sl_team_members (
    team_id BIGINT NOT NULL,
    user_id BIGINT NOT NULL,
    slot INTEGER NOT NULL CHECK (slot BETWEEN 11 AND 17),
    status VARCHAR(12) NOT NULL CHECK (status IN ('adding','active','replacing','removing')),
    joined_at BIGINT NOT NULL,
    PRIMARY KEY (team_id, user_id),
    UNIQUE (team_id, slot),
    FOREIGN KEY (team_id) REFERENCES sl_teams(id),
    FOREIGN KEY (user_id) REFERENCES sl_users(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

-- A new applicant has no user until the owner approves. Rebinding keeps the old
-- identity and slot. Only the device about to be approved may replace previous_key.
CREATE TABLE IF NOT EXISTS sl_requests (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    team_id BIGINT NOT NULL,
    user_id BIGINT,
    nickname VARCHAR(24) NOT NULL,
    device CHAR(44) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    previous_key CHAR(44) CHARACTER SET ascii COLLATE ascii_bin,
    ticket_hash CHAR(64) CHARACTER SET ascii COLLATE ascii_bin NOT NULL UNIQUE,
    next_hash CHAR(64) CHARACTER SET ascii COLLATE ascii_bin,
    state VARCHAR(12) NOT NULL CHECK (state IN
        ('pending','adding','approved','removing','rejected','removed','expired','cancelled')),
    invitation VARBINARY(2048),
    created_at BIGINT NOT NULL,
    expires_at BIGINT NOT NULL,
    updated_at BIGINT NOT NULL,
    handled_by BIGINT,
    live_device CHAR(44) CHARACTER SET ascii COLLATE ascii_bin GENERATED ALWAYS AS
        (IF(state IN ('pending','adding','approved','removing'),device,NULL)) STORED,
    changing_user BIGINT GENERATED ALWAYS AS
        (IF(state IN ('pending','adding') AND previous_key IS NOT NULL,user_id,NULL)) STORED,
    UNIQUE (team_id,live_device),
    UNIQUE (team_id,changing_user),
    KEY sl_expiry (team_id,state,expires_at),
    FOREIGN KEY (user_id) REFERENCES sl_users(id),
    FOREIGN KEY (team_id) REFERENCES sl_teams(id),
    FOREIGN KEY (handled_by) REFERENCES sl_users(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

-- Audit events contain identifiers and fixed operation names, no request bodies.
CREATE TABLE IF NOT EXISTS sl_logs (
    id BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    user_id BIGINT,
    team_id BIGINT NOT NULL,
    action VARCHAR(24) NOT NULL,
    target_id BIGINT,
    result VARCHAR(16) NOT NULL,
    detail VARCHAR(96) NOT NULL,
    created_at BIGINT NOT NULL,
    KEY sl_team_history (team_id,id),
    FOREIGN KEY (team_id) REFERENCES sl_teams(id),
    FOREIGN KEY (user_id) REFERENCES sl_users(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
