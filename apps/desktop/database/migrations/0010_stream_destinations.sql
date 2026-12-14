-- Milestone 7f: several stream destinations. The main destination keeps its row (sort
-- order 0); additional destinations are further rows of the project with their own name,
-- on/off switch and order. Stream keys stay in the OS credential store.
ALTER TABLE stream_profiles ADD COLUMN enabled INTEGER NOT NULL DEFAULT 1;
ALTER TABLE stream_profiles ADD COLUMN sort_order INTEGER NOT NULL DEFAULT 0;
