-- Milestone 4: scenes and their layers.
-- Geometry and crop are fractions (of the canvas / of the source frame).
-- source_id references an input; it has no foreign key because later milestones allow
-- other source kinds (e.g. nested scenes).
CREATE TABLE scenes (
    id TEXT PRIMARY KEY NOT NULL,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    sort_order INTEGER NOT NULL
);
CREATE INDEX idx_scenes_project_order ON scenes(project_id, sort_order);

CREATE TABLE scene_items (
    id TEXT PRIMARY KEY NOT NULL,
    scene_id TEXT NOT NULL REFERENCES scenes(id) ON DELETE CASCADE,
    source_id TEXT NOT NULL,
    z_order INTEGER NOT NULL,
    x REAL NOT NULL,
    y REAL NOT NULL,
    width REAL NOT NULL,
    height REAL NOT NULL,
    opacity REAL NOT NULL DEFAULT 1.0,
    crop_left REAL NOT NULL DEFAULT 0.0,
    crop_top REAL NOT NULL DEFAULT 0.0,
    crop_right REAL NOT NULL DEFAULT 0.0,
    crop_bottom REAL NOT NULL DEFAULT 0.0,
    visible INTEGER NOT NULL DEFAULT 1,
    chroma_key TEXT NOT NULL DEFAULT '{}'
);
CREATE INDEX idx_scene_items_scene_order ON scene_items(scene_id, z_order);
