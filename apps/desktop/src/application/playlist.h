#pragma once

#include "application/input_definition.h"

#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <vector>

namespace fusion::application {

// Audio playlist input (InputType::Playlist): sound files played one after the other, without
// a gap. It has a transport like a clip (play, pause, position in the playing file), a track
// number (previous and next file), loop over the whole list and shuffle. Its picture is made
// from its sound, like a sound-only clip's. Its sound does not follow Program by default
// (a backsound): the operator plays it.

// Keys used in InputDefinition::settings of a playlist (loop: input_settings::kLoop, default
// true).
namespace playlist_settings {
inline constexpr auto kTracks = "tracks"; // array of {"file": path}
inline constexpr auto kTrackFile = "file";
inline constexpr auto kShuffle = "shuffle"; // bool, default false: a new order for every round
} // namespace playlist_settings

inline constexpr int kMaxTracks = 1000;

// The files in the order listed; entries without a file are left out.
[[nodiscard]] QStringList playlistTracks(const InputDefinition& input);
[[nodiscard]] bool playlistShuffles(const InputDefinition& input);

// The order in which the files are played, as indexes into the tracks: as listed, or
// shuffled with the seed (the same seed gives the same order).
[[nodiscard]] std::vector<int> playlistOrder(int count, bool shuffle, quint32 seed);

// Where a playlist is: the files in their playing order and the one playing. Shuffle makes a
// new order for every round (never the same file twice in a row across rounds). A value
// type: a copy can look ahead (GstInputSource prepares the next file with one).
class PlaylistCursor {
public:
    PlaylistCursor() = default;
    // At the first file of a new order; seed: the shuffle of the first round (the next
    // rounds use the following seeds).
    PlaylistCursor(QStringList tracks, bool shuffle, bool loop, quint32 seed);

    [[nodiscard]] int count() const { return static_cast<int>(m_order.size()); }
    // Of the playing file, in the playing order, from 0; 0 for an empty list.
    [[nodiscard]] int position() const { return m_position; }
    // The playing file; empty for an empty list.
    [[nodiscard]] QString current() const;
    [[nodiscard]] bool loops() const { return m_loop; }

    // To the following file; at the end, to the first of a new round (loop), else false and
    // nothing changes.
    bool advance();
    // Previous (-1) or next (+1) file chosen by the operator: around the ends with loop,
    // else no further than the first or last file. False if it stays.
    bool step(int delta);
    // To a position of the playing order (clamped).
    void goTo(int position);

    // Changed files or options. The playing file stays the playing one when it is still in
    // the list (true); else the cursor is at the first file (false). A new order when the
    // files or shuffle changed.
    bool update(QStringList tracks, bool shuffle, bool loop);

    bool operator==(const PlaylistCursor&) const = default;

private:
    void newOrder();

    QStringList m_tracks;
    std::vector<int> m_order;
    int m_position = 0;
    bool m_shuffle = false;
    bool m_loop = true;
    quint32 m_seed = 0;
};

// Name of a file for the operator: the file name without its extension.
[[nodiscard]] QString trackTitle(const QString& file);

} // namespace fusion::application
