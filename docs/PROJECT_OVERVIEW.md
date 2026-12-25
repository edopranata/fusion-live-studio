# Project Overview

## Vision

Fusion Live Studio is a professional desktop application for live video production,
broadcasting, streaming and recording. It is independent software that combines:

- **Live production** (switcher-style workflow): preview/program switching, transitions,
  replay, recording, audio mixing and broadcasting.
- **Scene composition and extensibility**: scenes, browser sources, filters, plugins,
  virtual camera.
- **Own features**: AI production assistant, automation, device management, remote control.

No proprietary source code, branding or assets from other products are used.

## Platforms

| Platform | Role |
|---|---|
| macOS (Apple Silicon) | Primary development platform |
| Windows | Validation after the foundation is stable |
| Linux | Validation after the foundation is stable |

## Use cases

Live streaming, seminars and conferences, webinars, online classes, event and concert
production, multi-camera production, online broadcasting, recording.

## Output formats

- Initial: 1920×1080 at 30 and 60 fps.
- Advanced: 3840×2160 at 30 and 60 fps.
- Resolution and frame rate are configurable per project (rational frame rates such as
  30000/1001 are supported by the data model). 4K60 is a target capability, not a
  guarantee on every hardware configuration.

## Priorities

1. Architectural correctness 2. Multimedia stability 3. Real-time performance
4. Hardware compatibility 5. Cross-platform support 6. Maintainability
7. Extensibility 8. User experience.

Quality and stability of the multimedia engine take precedence over feature count.
