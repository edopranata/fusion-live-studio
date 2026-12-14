-- Milestone 5: audio mixer. Channel settings are stored with the input; buses (only the
-- master bus for now) have their own table so auxiliary buses can be added later.
ALTER TABLE inputs ADD COLUMN audio_volume REAL NOT NULL DEFAULT 1.0;
ALTER TABLE inputs ADD COLUMN audio_gain_db REAL NOT NULL DEFAULT 0.0;
ALTER TABLE inputs ADD COLUMN audio_muted INTEGER NOT NULL DEFAULT 0;
ALTER TABLE inputs ADD COLUMN audio_follow_video INTEGER NOT NULL DEFAULT 1;

CREATE TABLE audio_buses (
    id TEXT PRIMARY KEY NOT NULL,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    kind TEXT NOT NULL,
    name TEXT NOT NULL,
    volume REAL NOT NULL DEFAULT 1.0,
    muted INTEGER NOT NULL DEFAULT 0,
    UNIQUE (project_id, kind)
);
