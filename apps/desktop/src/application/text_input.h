#pragma once

#include "application/input_definition.h"
#include "core/result.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace fusion::application {

// Text inputs (Milestone 7h): tickers, news boxes, timers… drawn by a page template
// (integrations/browser/text_page.html). InputDefinition::settings may miss
// options or hold invalid ones (older or edited files); textSettings() returns the complete,
// checked set.
namespace text_settings {
inline constexpr auto kKind = "kind";             // see textKinds()
inline constexpr auto kText = "text";             // main text; ticker: one item per line;
                                                  // timer, countdown: caption above the time
inline constexpr auto kSubtitle = "subtitle";     // highlight: body; lower third: second line
inline constexpr auto kEndText = "end_text";      // countdown: shown at zero
inline constexpr auto kSeparator = "separator";   // ticker: between items
inline constexpr auto kSpeed = "speed";           // ticker: pixels per second on a 1080-line picture
inline constexpr auto kDirection = "direction";   // ticker: left, right
inline constexpr auto kCountTo = "count_to";      // countdown: duration, clock
inline constexpr auto kDuration = "duration_s";   // countdown to zero from this many seconds
inline constexpr auto kTargetTime = "target_time"; // countdown to this time of day, HH:mm
inline constexpr auto kSeconds = "show_seconds";  // clock
inline constexpr auto kDate = "show_date";        // clock
inline constexpr auto kDateLanguage = "date_language"; // clock: system, id, en
inline constexpr auto kFont = "font";             // family, empty: the system's sans-serif
inline constexpr auto kSize = "size";             // text height in pixels on a 1080-line picture
inline constexpr auto kBold = "bold";
inline constexpr auto kColor = "color";           // #rrggbb
inline constexpr auto kAccent = "accent";         // #rrggbb: title bar, stripe
inline constexpr auto kShadow = "shadow";
inline constexpr auto kAlign = "align";           // left, center, right
inline constexpr auto kPosition = "position";     // top|middle|bottom-left|center|right, or custom
inline constexpr auto kPosX = "pos_x";            // custom: 0–10000 of the picture's width: the box's
                                                  // left edge, middle or right edge, as kAlign says
inline constexpr auto kPosY = "pos_y";            // custom: 0–10000 of the height: the box's middle
inline constexpr auto kMargin = "margin";         // distance from the edges, 1080-line pixels; not custom
inline constexpr auto kBackground = "background"; // none, color, image, video
inline constexpr auto kBackColor = "back_color";  // #rrggbb
inline constexpr auto kOpacity = "back_opacity";  // 0–100 %, of the whole background
inline constexpr auto kBackFile = "back_file";    // image or video file
inline constexpr auto kAnimation = "animation";   // none, fade, slide (Show / Hide)
inline constexpr auto kCredits = "credits";       // credits: the lines, see creditsBlocks()
inline constexpr auto kWidth = "width";           // credits: column width, % of the picture's width
inline constexpr auto kColumn = "column";         // credits: left, center, right (left and right
                                                  // kMargin from the picture's edge)
} // namespace text_settings

// The lines of a credits input, an array of blocks. Only this form is stored and drawn (the
// page builds them with textContent): no markup, whatever was pasted into the editor.
//   {"type": "line" | "heading" | "pair", "align": "left" | "center" | "right",
//    "runs": [run…], "runs2": [run…] (pair: the name; "runs" is the role)}
//   run: {"text": "…", "bold": true, "italic": true, "underline": true,
//         "size": 25–400 (% of the input's text size), "color": "#rrggbb"}
// Options of a run are only present when set; a block without runs is an empty line.
namespace credits_blocks {
inline constexpr auto kType = "type";
inline constexpr auto kAlign = "align";
inline constexpr auto kRuns = "runs";
inline constexpr auto kRuns2 = "runs2";
inline constexpr auto kText = "text";
inline constexpr auto kBold = "bold";
inline constexpr auto kItalic = "italic";
inline constexpr auto kUnderline = "underline";
inline constexpr auto kSize = "size";
inline constexpr auto kColor = "color";
} // namespace credits_blocks

inline constexpr int kMaxCreditsBlocks = 3000;
inline constexpr int kMaxCreditsLength = 50000; // characters of all runs together

inline constexpr int kMaxTextLength = 10000;
inline constexpr int kMaxCountdownSeconds = 99 * 3600 + 59 * 60 + 59;

// ticker, highlight, lower_third, plain, timer, countdown, clock, credits.
[[nodiscard]] const QStringList& textKinds();

// Options a new text input of this kind starts with. Unknown kinds count as plain.
[[nodiscard]] QJsonObject defaultTextSettings(const QString& kind);

// Every option of a text input: stored values where they are valid, else the kind's
// defaults; numbers are clamped to their limits.
[[nodiscard]] QJsonObject textSettings(const InputDefinition& input);

// The checked blocks of a stored credits value: unknown keys and values are left out,
// lengths and numbers limited. Anything but an array gives no blocks.
[[nodiscard]] QJsonArray creditsBlocks(const QJsonValue& stored);

// Whether the input is a credits roll: a text input with a transport (play, pause, seek)
// like a clip.
[[nodiscard]] bool isCredits(const InputDefinition& input);

// Whether the input is a text input of a kind this version knows. A kind it does not know
// comes from a newer version: such an input is kept as it is (opened, saved, not shown).
[[nodiscard]] bool hasKnownTextKind(const InputDefinition& input);
// A text input of a kind from a newer version (a non-empty kind this version does not know).
[[nodiscard]] bool isTextFromNewerVersion(const InputDefinition& input);

// Checks what cannot be repaired silently: the kind and the text lengths.
[[nodiscard]] core::Result<void> validateTextSettings(const InputDefinition& input);

} // namespace fusion::application
