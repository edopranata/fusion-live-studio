-- Milestone 3: transition used by the switcher's AUTO command.
ALTER TABLE projects ADD COLUMN transition_type TEXT NOT NULL DEFAULT 'fade';
ALTER TABLE projects ADD COLUMN transition_duration_ms INTEGER NOT NULL DEFAULT 1000;
