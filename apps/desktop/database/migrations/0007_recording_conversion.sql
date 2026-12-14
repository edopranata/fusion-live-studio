-- Milestone 7a: convert Matroska recordings to MP4 when they are finished.
ALTER TABLE recording_profiles ADD COLUMN convert_to_mp4 INTEGER NOT NULL DEFAULT 0;
