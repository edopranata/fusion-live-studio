-- Groups of the Inputs panel (tabs next to "All", which is not stored). An input may be
-- in several groups; its rows go with the input or the group.
CREATE TABLE input_groups (
    id TEXT PRIMARY KEY NOT NULL,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    sort_order INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX idx_input_groups_project ON input_groups(project_id);

CREATE TABLE input_group_members (
    group_id TEXT NOT NULL REFERENCES input_groups(id) ON DELETE CASCADE,
    input_id TEXT NOT NULL REFERENCES inputs(id) ON DELETE CASCADE,
    PRIMARY KEY (group_id, input_id)
);
