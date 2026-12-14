-- Milestone 7c: audio routing and filters. Channels get a stereo position, a delay and
-- their bus routing; buses get a limiter and two auxiliary buses (rows of kind bus_a and
-- bus_b); filters of a channel are rows of audio_filters (one per kind); the stream and
-- the recording choose the bus they take their audio from.
ALTER TABLE inputs ADD COLUMN audio_pan REAL NOT NULL DEFAULT 0.0;
ALTER TABLE inputs ADD COLUMN audio_delay_ms INTEGER NOT NULL DEFAULT 0;
ALTER TABLE inputs ADD COLUMN audio_routes TEXT NOT NULL DEFAULT 'master';

ALTER TABLE audio_buses ADD COLUMN limiter INTEGER NOT NULL DEFAULT 0;

CREATE TABLE audio_filters (
    id TEXT PRIMARY KEY NOT NULL,
    input_id TEXT NOT NULL REFERENCES inputs(id) ON DELETE CASCADE,
    kind TEXT NOT NULL,
    enabled INTEGER NOT NULL DEFAULT 0,
    settings TEXT NOT NULL DEFAULT '{}',
    UNIQUE (input_id, kind)
);

ALTER TABLE stream_profiles ADD COLUMN audio_bus TEXT NOT NULL DEFAULT 'master';
ALTER TABLE recording_profiles ADD COLUMN audio_bus TEXT NOT NULL DEFAULT 'master';
