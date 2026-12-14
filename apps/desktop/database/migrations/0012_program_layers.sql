-- Program layers of the project (user request 2026-12-14): the inputs the operator put on
-- layers over Program, kept so that one click (Restore Layers) shows them again after the
-- project is opened. Opening a project shows no layer by itself.
CREATE TABLE program_layers (
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    layer INTEGER NOT NULL CHECK (layer BETWEEN 1 AND 8),
    input_id TEXT NOT NULL REFERENCES inputs(id) ON DELETE CASCADE,
    PRIMARY KEY (project_id, layer)
);
