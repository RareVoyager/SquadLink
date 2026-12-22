-- SPDX-License-Identifier: LicenseRef-MITNC-1.0
-- SQLite. Executed once inside the initial write transaction.
-- UTC timestamps are Unix seconds. The owner occupies slot 11.
CREATE TABLE IF NOT EXISTS sl_users (
    id INTEGER PRIMARY KEY,
    nickname TEXT NOT NULL,
    public_key TEXT UNIQUE,
    recovery_hash TEXT UNIQUE,
    status TEXT NOT NULL CHECK (status IN ('adding','active','removed')),
    created_at INTEGER NOT NULL,
    updated_at INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS sl_teams (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL,
    join_code TEXT NOT NULL UNIQUE,
    owner_id INTEGER NOT NULL,
    gateway TEXT NOT NULL UNIQUE,
    origin TEXT NOT NULL,
    max_members INTEGER NOT NULL DEFAULT 7 CHECK (max_members BETWEEN 2 AND 7),
    status TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open','closed')),
    created_at INTEGER NOT NULL,
    updated_at INTEGER NOT NULL,
    CHECK (join_code GLOB '[0-9][0-9][0-9][0-9][0-9][0-9]'),
    FOREIGN KEY (owner_id) REFERENCES sl_users(id)
);

CREATE TABLE IF NOT EXISTS sl_team_members (
    team_id INTEGER NOT NULL,
    user_id INTEGER NOT NULL,
    slot INTEGER NOT NULL CHECK (slot BETWEEN 11 AND 17),
    status TEXT NOT NULL CHECK (status IN ('adding','active','replacing','removing')),
    joined_at INTEGER NOT NULL,
    PRIMARY KEY (team_id, user_id),
    UNIQUE (team_id, slot),
    FOREIGN KEY (team_id) REFERENCES sl_teams(id),
    FOREIGN KEY (user_id) REFERENCES sl_users(id)
);

-- A new applicant has no user until the owner approves. Rebinding keeps the old
-- identity and slot. Only the device about to be approved may replace previous_key.
CREATE TABLE IF NOT EXISTS sl_requests (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    team_id INTEGER NOT NULL,
    user_id INTEGER,
    nickname TEXT NOT NULL,
    device TEXT NOT NULL,
    previous_key TEXT,
    ticket_hash TEXT NOT NULL UNIQUE,
    next_hash TEXT,
    state TEXT NOT NULL CHECK (state IN
        ('pending','adding','approved','removing','rejected','removed','expired','cancelled')),
    invitation TEXT,
    created_at INTEGER NOT NULL,
    expires_at INTEGER NOT NULL,
    updated_at INTEGER NOT NULL,
    handled_by INTEGER,
    FOREIGN KEY (user_id) REFERENCES sl_users(id),
    FOREIGN KEY (team_id) REFERENCES sl_teams(id),
    FOREIGN KEY (handled_by) REFERENCES sl_users(id)
);
CREATE UNIQUE INDEX sl_live_device ON sl_requests(team_id, device)
    WHERE state IN ('pending','adding','approved','removing');
CREATE UNIQUE INDEX sl_one_change ON sl_requests(team_id, user_id)
    WHERE state IN ('pending','adding') AND previous_key IS NOT NULL;
CREATE INDEX sl_expiry ON sl_requests(team_id,state,expires_at);

-- Audit events contain identifiers and fixed operation names, no request bodies.
CREATE TABLE IF NOT EXISTS sl_logs (
    id INTEGER PRIMARY KEY,
    user_id INTEGER,
    team_id INTEGER NOT NULL,
    action TEXT NOT NULL,
    target_id INTEGER,
    result TEXT NOT NULL,
    detail TEXT NOT NULL,
    created_at INTEGER NOT NULL,
    FOREIGN KEY (team_id) REFERENCES sl_teams(id),
    FOREIGN KEY (user_id) REFERENCES sl_users(id)
);
CREATE INDEX sl_team_history ON sl_logs(team_id,id);
PRAGMA user_version=1;
