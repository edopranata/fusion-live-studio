-- Milestone 7e: PTZ cameras. A project lists the cameras the PTZ controller drives; each
-- camera may be linked to the input that shows its video, so the controller can follow
-- Preview. Passwords are never stored here: they live in the OS credential store.
CREATE TABLE ptz_cameras (
    id TEXT PRIMARY KEY NOT NULL,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    protocol TEXT NOT NULL DEFAULT 'onvif',
    address TEXT NOT NULL,
    username TEXT NOT NULL DEFAULT '',
    input_id TEXT,
    pan_tilt_speed INTEGER NOT NULL DEFAULT 50,
    zoom_speed INTEGER NOT NULL DEFAULT 50,
    sort_order INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX idx_ptz_cameras_project ON ptz_cameras(project_id);
