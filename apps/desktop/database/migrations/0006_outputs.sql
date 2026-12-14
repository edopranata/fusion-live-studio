-- Milestone 6: streaming and recording profiles. One row of each per project for now;
-- the tables allow several destinations later. Stream keys are never stored here: they
-- are kept in the operating system's credential store.
CREATE TABLE stream_profiles (
    id TEXT PRIMARY KEY NOT NULL,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    protocol TEXT NOT NULL,
    server_url TEXT NOT NULL DEFAULT '',
    video_bitrate_kbps INTEGER NOT NULL,
    audio_bitrate_kbps INTEGER NOT NULL,
    encoder TEXT NOT NULL,
    keyframe_interval_s INTEGER NOT NULL
);

CREATE TABLE recording_profiles (
    id TEXT PRIMARY KEY NOT NULL,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    format TEXT NOT NULL,
    directory TEXT NOT NULL DEFAULT '',
    video_bitrate_kbps INTEGER NOT NULL,
    audio_bitrate_kbps INTEGER NOT NULL,
    encoder TEXT NOT NULL
);
