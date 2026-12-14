-- Migration 0002: input sources.
-- settings holds a JSON object whose keys depend on the input type
-- (see src/application/input_definition.h).

CREATE TABLE inputs (
    id         TEXT    PRIMARY KEY NOT NULL,
    project_id TEXT    NOT NULL REFERENCES projects (id) ON DELETE CASCADE,
    name       TEXT    NOT NULL CHECK (length(name) > 0),
    type       TEXT    NOT NULL,
    settings   TEXT    NOT NULL DEFAULT '{}',
    enabled    INTEGER NOT NULL DEFAULT 1,
    sort_order INTEGER NOT NULL
);

CREATE INDEX idx_inputs_project_order ON inputs (project_id, sort_order);
