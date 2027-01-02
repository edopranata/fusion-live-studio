# Database Schema

## Project file (`*.flsproj`)

A project file is a SQLite 3 database. It holds exactly one row in `projects`. Large media
is never stored in the database; later tables will reference media by file path or managed
asset id.

Connections enable `PRAGMA foreign_keys = ON`. Writes use transactions.

### `schema_migrations`

| Column | Type | Notes |
|---|---|---|
| version | INTEGER PK | Migration number |
| name | TEXT | Migration name |
| applied_at | TEXT | ISO-8601 UTC timestamp |

A file without this table is not treated as a project and is never modified.
A file whose highest version is newer than the application supports is refused
(`UnsupportedVersion`).

### `projects` (migration 0001)

| Column | Type | Constraint |
|---|---|---|
| id | TEXT PK | UUID without braces |
| name | TEXT | non-empty, ≤ 200 chars (validated in code) |
| video_width | INTEGER | > 0; 16–7680, even (validated in code) |
| video_height | INTEGER | > 0; 16–4320, even (validated in code) |
| frame_rate_num | INTEGER | > 0 |
| frame_rate_den | INTEGER | > 0, default 1; rate must be 1–240 fps |
| audio_sample_rate | INTEGER | 44100, 48000 or 96000 (validated in code) |
| created_at | TEXT | ISO-8601 UTC with milliseconds |
| modified_at | TEXT | ISO-8601 UTC with milliseconds |

On load, every field is validated; invalid data yields `InvalidData` and the project is
not opened.

### `inputs` (migration 0002)

| Column | Type | Notes |
|---|---|---|
| id | TEXT PK | UUID |
| project_id | TEXT FK → projects.id | ON DELETE CASCADE |
| name | TEXT | non-empty, ≤ 100 chars |
| type | TEXT | `test_pattern`, `camera`, `video_file`, `image`, `audio_device` (since 0005), `replay` (M7a, no migration), `ndi` (M7d, no migration), `ip_camera` (M7e, no migration), `document` (M7l, no migration) |
| settings | TEXT | JSON object: `pattern`, `tone` · `device_id`, `device_name` · `file_path`, `loop`, `auto_play`, `auto_pause` · `iso_record` (cameras, clips, test patterns, NDI, IP cameras, windows; M7a) · `buffer_seconds` (10–600, default 60), `replay_seconds` (2–60, default 8) for `replay` · `ndi_name` (source name, "MACHINE (Source)") for `ndi` · `url` (rtsp:// or rtsps://, never with credentials), `username` for `ip_camera` (password in the OS credential store, account `camera-password/<input id>`) · `url` (http, https or file), `page_width`, `page_height` (0 = project size), `page_fps` (1–60, default 30), `transparent` (default false), `custom_css`, `page_audio` (the page's sound as a mixer channel, default false; M9) for `browser` · the options in `src/application/text_input.h` (`kind`, `text`, `subtitle`, `size`, `color`, `background`, `position` (nine places or `custom` with `pos_x`, `pos_y`, 0–10000 of the picture), …) for `text` · `window_app` (bundle id), `window_title`, `window_audio` (default true), `window_cursor` (the mouse pointer in the picture, default false) for `window` (M7j) · `picture` (object: `fit` = fit, fill or custom; `x`, `y`, `width`, `height`, `crop_left`, `crop_top`, `crop_right`, `crop_bottom` as fractions; absent = whole picture; M7k; style, only when not the default: `border_width` (0–40), `border_color` ("#rrggbb"), `corner_radius` (0–540), `shadow` (0–60) in pixels of a 1080-line picture, `opacity` (0–1), `mirror`; M9) for inputs with video · `file_path`, `page` (from 1, default 1) for `document` (M7l) · `layer_position` (auto, full, top-left, …) for inputs with video · `mini` (shown small in the Inputs panel, marked as done; default false; M9) for any input |
| enabled | INTEGER | 0/1 |
| sort_order | INTEGER | display order; index `(project_id, sort_order)` |

Saving replaces all input rows of the project inside the save transaction. Unknown types or
invalid settings make the project fail to load with `InvalidData`. Files with schema
version 1 are upgraded when opened.

### `projects` columns added by migration 0003

| Column | Type | Notes |
|---|---|---|
| transition_type | TEXT NOT NULL DEFAULT 'fade' | `cut`, `fade`, `fade_black`, `push_…`, `cover_…`, `uncover_…` (each `left`, `right`, `up`, `down`), `zoom_in` or `zoom_out`; transition run by AUTO and the T-bar |
| transition_duration_ms | INTEGER NOT NULL DEFAULT 1000 | 100–10000 (validated in code) |

Files with schema version 2 are upgraded when opened and get a one-second fade.

### `scenes` and `scene_items` (migration 0004)

`scenes`:

| Column | Type | Notes |
|---|---|---|
| id | TEXT PK | UUID; never equal to an input id (scenes and inputs are both switcher sources) |
| project_id | TEXT FK → projects.id | ON DELETE CASCADE |
| name | TEXT | non-empty, ≤ 100 chars |
| sort_order | INTEGER | display order; index `(project_id, sort_order)` |

`scene_items` (layers):

| Column | Type | Notes |
|---|---|---|
| id | TEXT PK | UUID |
| scene_id | TEXT FK → scenes.id | ON DELETE CASCADE |
| source_id | TEXT | input id (no FK: removing an input removes its layers in code) |
| z_order | INTEGER | 0 = bottom layer; index `(scene_id, z_order)` |
| x, y | REAL | top-left corner in canvas fractions, −2…3 |
| width, height | REAL | size in canvas fractions, 0.01…4 |
| opacity | REAL | 0…1 |
| crop_left, crop_top, crop_right, crop_bottom | REAL | source fractions; left + right and top + bottom ≤ 0.95 |
| visible | INTEGER | 0/1 |
| chroma_key | TEXT | JSON: `enabled`, `color` (`green`, `blue`, `custom`), `custom_color` (`#rrggbb`), `similarity` (1–90), `smoothness` (0–64) |

Saving replaces all scene and layer rows of the project inside the save transaction.
Files with schema version 3 are upgraded when opened and have no scenes.

### Audio (migration 0005)

Columns added to `inputs` (mixer channel of an input with audio):

| Column | Type | Notes |
|---|---|---|
| audio_volume | REAL NOT NULL DEFAULT 1.0 | fader, linear amplitude 0…3.162 (+10 dB) |
| audio_gain_db | REAL NOT NULL DEFAULT 0.0 | trim, −20…+20 dB |
| audio_muted | INTEGER NOT NULL DEFAULT 0 | 0/1 |
| audio_follow_video | INTEGER NOT NULL DEFAULT 1 | 0/1; audio-follows-video (AFV). New audio inputs (microphones) are created with 0 |

`audio_buses`:

| Column | Type | Notes |
|---|---|---|
| id | TEXT PK | UUID (v5 of the project id for the master bus) |
| project_id | TEXT FK → projects.id | ON DELETE CASCADE |
| kind | TEXT | `master` (only kind so far); UNIQUE `(project_id, kind)` |
| name | TEXT | "Master" |
| volume | REAL | linear amplitude 0…3.162 |
| muted | INTEGER | 0/1 |

Solo and the monitor output are not stored in the project (solo is live state, the
monitor device is a machine setting in `settings.json`). Files with schema version 4 are
upgraded when opened: channels at 0 dB with AFV on, master at 0 dB.

### Audio routing (migration 0008)

Columns added to `inputs`:

| Column | Type | Notes |
|---|---|---|
| audio_pan | REAL NOT NULL DEFAULT 0 | balance −1 (left) … 1 (right) |
| audio_delay_ms | INTEGER NOT NULL DEFAULT 0 | 0…500 |
| audio_routes | TEXT NOT NULL DEFAULT 'master' | comma list of bus kinds (`master`, `bus_a`, `bus_b`); may be empty |

`audio_buses` gets `limiter INTEGER NOT NULL DEFAULT 0` and now holds three rows per
project, kinds `master`, `bus_a`, `bus_b` (names "Master", "Bus A", "Bus B").
`stream_profiles` and `recording_profiles` get `audio_bus TEXT NOT NULL DEFAULT 'master'`.

`audio_filters` (one row per channel and filter kind; only filters that differ from the
defaults are stored):

| Column | Type | Notes |
|---|---|---|
| id | TEXT PK | UUID |
| input_id | TEXT FK → inputs.id | ON DELETE CASCADE |
| kind | TEXT | `gate`, `eq`, `compressor`, `channels`; UNIQUE `(input_id, kind)` |
| enabled | INTEGER | 0/1 |
| settings | TEXT | JSON: gate `{threshold_db}`, eq `{low_db, mid_db, high_db}`, compressor `{threshold_db, ratio, makeup_db}`, channels `{mode}` |

The `channels` row (no migration, 2026-12-29) holds the input channels of the channel:
`mode` is `left` or `right` (one side of the input on both sides); no row means stereo.
Older versions ignore the kind; an unknown mode is read as stereo.

Files with schema version 7 are upgraded when opened: every channel goes to the master
only, centered, without delay or filters; Bus A and Bus B at 0 dB; stream and recording
use the master.

### Outputs (migration 0006)

One row of each per project (ids are v5 UUIDs of the project id); since migration 0010
`stream_profiles` holds additional destinations too (see below). **The stream key is never stored in the project**: it is
kept in the operating system's credential store under `stream-key/<project id>`
(service `FusionLiveStudio`).

`stream_profiles`:

| Column | Type | Notes |
|---|---|---|
| id | TEXT PK | UUID |
| project_id | TEXT FK → projects.id | ON DELETE CASCADE |
| name | TEXT | "Stream" |
| protocol | TEXT | `rtmp`, `rtmps`, `srt` |
| server_url | TEXT NOT NULL DEFAULT '' | without the key; empty = not configured |
| video_bitrate_kbps | INTEGER | 500…100000 (default 6000) |
| audio_bitrate_kbps | INTEGER | 64…320 (default 160) |
| encoder | TEXT | `auto`, `hardware`, `x264` |
| keyframe_interval_s | INTEGER | 1…10 (default 2) |
| audio_bus | TEXT | `master`, `bus_a`, `bus_b` (migration 0008) |
| enabled | INTEGER NOT NULL DEFAULT 1 | 0/1; additional destinations only (the main one is always used) (migration 0010) |
| sort_order | INTEGER NOT NULL DEFAULT 0 | 0 = main destination, 1… = additional destinations in list order (migration 0010) |

`recording_profiles`:

| Column | Type | Notes |
|---|---|---|
| id | TEXT PK | UUID |
| project_id | TEXT FK → projects.id | ON DELETE CASCADE |
| name | TEXT | "Recording" |
| format | TEXT | `mkv` (default), `mp4` |
| directory | TEXT NOT NULL DEFAULT '' | empty = the user's Movies folder |
| video_bitrate_kbps | INTEGER | 500…100000 (default 20000) |
| audio_bitrate_kbps | INTEGER | 64…320 (default 192) |
| encoder | TEXT | `auto`, `hardware`, `x264` |
| convert_to_mp4 | INTEGER NOT NULL DEFAULT 0 | migration 0007: 1 = write an MP4 copy of each finished MKV |

Files with schema version 5 are upgraded when opened and get the defaults; files with
schema version 6 get `convert_to_mp4 = 0`.

Replay settings are options of the replay input (see `inputs.settings`), so the planned
`replay_profiles` table is not needed yet.

### Multiple stream destinations (migration 0010)

The main destination is the `stream_profiles` row whose id is the v5 UUID of the project id
with `stream-profile` (sort order 0); files without such a row use their first row. Other
rows are additional destinations (at most 4, names 1–50 characters, ids unique). Their
keys are in the credential store under `stream-key/<project id>/<destination id>`; the
main key stays under `stream-key/<project id>`. Keys stay there when a destination is
removed (the removal is final only when the project is saved; *Remove Key* deletes one).
The JSON export lists them under `outputs.extra_streams` (id, name, enabled and the stream
fields; server address redacted, no key).

### PTZ cameras (migration 0009)

`ptz_cameras`: one row per PTZ camera of the project, in list order.

| Column | Type | Notes |
|---|---|---|
| id | TEXT PK | UUID |
| project_id | TEXT FK → projects(id), cascade | |
| name | TEXT | 1–100 characters |
| protocol | TEXT | `onvif` |
| address | TEXT | `host[:port]` or the device service URL; no credentials |
| username | TEXT | Default empty |
| input_id | TEXT, nullable | Input that shows the camera's video; cleared when the input is removed, ignored on load if the input no longer exists |
| pan_tilt_speed, zoom_speed | INTEGER | 1–100 (%), default 50 |
| sort_order | INTEGER | |

Passwords are never stored here: they are in the OS credential store under
`ptz-password/<camera id>`. They stay there when a camera is removed (the removal is only
final when the project is saved).

### Input groups (migration 0011)

Tabs of the Inputs panel next to *All* (which shows every input and is not stored). An
input may be in several groups; the order of the inputs is that of `inputs.sort_order`.

`input_groups`: one row per group, in tab order.

| Column | Type | Notes |
|---|---|---|
| id | TEXT PK | UUID |
| project_id | TEXT FK → projects(id), cascade | |
| name | TEXT | 1–40 characters |
| sort_order | INTEGER | |

`input_group_members`: `group_id` (FK → input_groups(id), cascade) and `input_id`
(FK → inputs(id), cascade), primary key of both. Members whose input no longer exists are
ignored on load.

### Program layers (migration 0012)

`program_layers`: the inputs the operator put on layers over Program, kept with the project
so that *Restore Layers* shows them again with one click. Opening a project shows no layer
by itself. Updated when an input is put on a layer or taken off by hand; *Layers Off* and an
input that leaves its layer for Program keep it.

| Column | Type | Notes |
|---|---|---|
| project_id | TEXT FK → projects(id), cascade | |
| layer | INTEGER | 1–8 (1 is the lowest); primary key with project_id |
| input_id | TEXT FK → inputs(id), cascade | an input with a picture, on one layer at most |

Rows whose input no longer exists, has no picture, or repeats a layer or an input are
ignored on load.

### Planned tables

From the specification, added by later migrations as their features are implemented:
`transitions`, `replay_profiles`, `titles`, `macros`,
`shortcuts`, `plugins`, `output_profiles`, `device_profiles`. MIDI mappings are not a
table: they belong to the machine and are kept in the application settings (2026-12-25).

### Adding a migration

1. Create `database/migrations/NNNN_description.sql` (next number, zero-padded).
2. Register it in `kBuiltInMigrations` in `src/storage/migrations.cpp` and in the
   `qt_add_resources` list in `src/storage/CMakeLists.txt`.
3. Never modify a migration that has been released.
4. Add tests and update this document.

## Portable JSON configuration

`File → Export Configuration (JSON)` writes:

```json
{
  "format": "fusion-live-studio-project",
  "format_version": 1,
  "project": {
    "id": "5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10",
    "name": "Live Production",
    "resolution": { "width": 1920, "height": 1080 },
    "fps": 60,
    "frame_rate": { "numerator": 60, "denominator": 1 },
    "created_at": "2026-12-10T14:00:00.000Z",
    "modified_at": "2026-12-10T14:05:00.000Z"
  },
  "audio": { "sample_rate": 48000, "master_bus": "master",
             "master": { "volume": 1, "muted": false } },
  "inputs": [
    { "id": "…", "name": "Camera 1", "type": "camera", "enabled": true,
      "settings": { "device_id": "…", "device_name": "FaceTime HD Camera" },
      "audio": { "volume": 1, "gain_db": 0, "muted": false, "follows_video": true } }
  ],
  "transition": { "type": "fade", "duration_ms": 1000 },
  "outputs": {
    "stream": { "protocol": "rtmp", "server_url": "rtmp://live.example.com/app",
                "video_bitrate_kbps": 6000, "audio_bitrate_kbps": 160,
                "encoder": "auto", "keyframe_interval_s": 2 },
    "recording": { "format": "mkv", "directory": "", "video_bitrate_kbps": 20000,
                   "audio_bitrate_kbps": 192, "encoder": "auto", "convert_to_mp4": false }
  },
  "scenes": [
    { "id": "…", "name": "Interview",
      "items": [
        { "id": "…", "source_id": "…", "x": 0.67, "y": 0.67, "width": 0.3, "height": 0.3,
          "opacity": 1, "visible": true,
          "crop": { "left": 0, "top": 0, "right": 0, "bottom": 0 },
          "chroma_key": { "enabled": false, "color": "green", "custom_color": "#00ff00",
                          "similarity": 20, "smoothness": 2 } }
      ] }
  ],
  "ptz_cameras": [
    { "id": "…", "name": "Stage PTZ", "protocol": "onvif", "address": "192.168.1.20",
      "username": "admin", "input_id": "…", "pan_tilt_speed": 50, "zoom_speed": 50 }
  ],
  "input_groups": [
    { "id": "…", "name": "Bumper", "inputs": ["…", "…"] }
  ],
  "program_layers": [
    { "layer": 1, "input_id": "…" }
  ]
}
```

When reading, `frame_rate` is preferred; an integer `fps` is accepted (matching the
example in the specification). The `transition`, `scenes` and mixer (`audio.master`,
per-input `audio`) sections are exported but not yet read on import. Sections from the specification example (`outputs`) are added when those
features exist. Unknown fields are ignored.

## Application settings (`settings.json`)

Stored in the platform config directory
(macOS: `~/Library/Preferences/FusionLiveStudio/FusionLiveStudio/settings.json`).

```json
{
  "version": 1,
  "recent_projects": ["/path/show.flsproj"],
  "last_project_directory": "/path",
  "default_video": { "width": 1920, "height": 1080, "fps": 30 },
  "audio_monitor": { "enabled": true, "device_id": "", "volume": 1, "source": "master" },
  "ndi_output": { "name": "Fusion Live Studio" },
  "asio_channels": {
    "{568C8866-6963-470E-B451-3A2A457F36DB}": {
      "driver": "Maono ASIO",
      "inputs": ["In 1", "In 2", "Playback 1", "Playback 2"],
      "outputs": ["HP Out 1", "HP Out 2", "Stream Out 1", "Stream Out 2"]
    }
  }
}
```

`asio_channels` (Windows) keeps the channel names of the ASIO drivers, by the driver's CLSID,
as read with *Add Input › Read ASIO channels*. A driver with names is listed once per pair of
its channels ("Maono ASIO · Stream Out 1/2"); its first pair keeps the driver's name as its
device id, so devices chosen before the channels were read stay chosen. Missing: the driver's
first two channels only.

`ndi_output.name` is the NDI source name of the program output (an empty name falls back to
the default); the output itself is never started automatically.

`audio_monitor.source` is the bus the monitor hears (`master`, `bus_a`, `bus_b`; unknown
values fall back to `master`).

A corrupt file is reported in the log and replaced with defaults on the next save.
