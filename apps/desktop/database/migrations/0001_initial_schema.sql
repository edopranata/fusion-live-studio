-- Migration 0001: initial project schema.
-- A project file (*.flsproj) is a SQLite database holding exactly one row in `projects`.
-- Statements are separated by semicolons; do not use '--' or ';' inside string literals.

CREATE TABLE projects (
    id                TEXT    PRIMARY KEY NOT NULL,
    name              TEXT    NOT NULL CHECK (length(name) > 0),
    video_width       INTEGER NOT NULL CHECK (video_width > 0),
    video_height      INTEGER NOT NULL CHECK (video_height > 0),
    frame_rate_num    INTEGER NOT NULL CHECK (frame_rate_num > 0),
    frame_rate_den    INTEGER NOT NULL DEFAULT 1 CHECK (frame_rate_den > 0),
    audio_sample_rate INTEGER NOT NULL DEFAULT 48000 CHECK (audio_sample_rate > 0),
    created_at        TEXT    NOT NULL,
    modified_at       TEXT    NOT NULL
);
