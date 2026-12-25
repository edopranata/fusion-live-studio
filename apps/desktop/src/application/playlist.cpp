#include "application/playlist.h"

#include "application/slideshow.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>
#include <utility>

namespace fusion::application {

namespace keys = playlist_settings;

QStringList playlistTracks(const InputDefinition& input)
{
    QStringList tracks;
    const QJsonArray entries = input.settings.value(QLatin1String(keys::kTracks)).toArray();
    for (const QJsonValue& value : entries) {
        if (tracks.size() >= kMaxTracks) {
            break;
        }
        const QString file = value.toObject().value(QLatin1String(keys::kTrackFile)).toString();
        if (!file.trimmed().isEmpty()) {
            tracks.append(file);
        }
    }
    return tracks;
}

bool playlistShuffles(const InputDefinition& input)
{
    return input.settings.value(QLatin1String(keys::kShuffle)).toBool(false);
}

std::vector<int> playlistOrder(int count, bool shuffle, quint32 seed)
{
    return slideOrder(count, shuffle, seed); // the same order on every system
}

PlaylistCursor::PlaylistCursor(QStringList tracks, bool shuffle, bool loop, quint32 seed)
    : m_tracks(std::move(tracks))
    , m_shuffle(shuffle)
    , m_loop(loop)
    , m_seed(seed)
{
    m_order = playlistOrder(static_cast<int>(m_tracks.size()), m_shuffle, m_seed);
}

QString PlaylistCursor::current() const
{
    if (m_order.empty()) {
        return {};
    }
    return m_tracks.at(m_order[static_cast<std::size_t>(m_position)]);
}

void PlaylistCursor::newOrder()
{
    const int last = m_order.empty() ? -1 : m_order.back();
    ++m_seed;
    m_order = playlistOrder(static_cast<int>(m_tracks.size()), m_shuffle, m_seed);
    // A new round does not start with the file that ended the last one.
    if (m_shuffle && m_order.size() > 1 && m_order.front() == last) {
        std::swap(m_order[0], m_order[1]);
    }
}

bool PlaylistCursor::advance()
{
    if (m_order.empty()) {
        return false;
    }
    if (m_position + 1 < count()) {
        ++m_position;
        return true;
    }
    if (!m_loop) {
        return false;
    }
    if (m_shuffle) {
        newOrder();
    }
    m_position = 0;
    return true;
}

bool PlaylistCursor::step(int delta)
{
    if (m_order.empty() || delta == 0) {
        return false;
    }
    int next = m_position + (delta > 0 ? 1 : -1);
    if (next < 0 || next >= count()) {
        if (!m_loop || count() < 2) {
            return false;
        }
        next = (next + count()) % count();
    }
    m_position = next;
    return true;
}

void PlaylistCursor::goTo(int position)
{
    m_position = m_order.empty() ? 0 : std::clamp(position, 0, count() - 1);
}

bool PlaylistCursor::update(QStringList tracks, bool shuffle, bool loop)
{
    const QString playing = current();
    m_loop = loop;
    if (tracks == m_tracks && shuffle == m_shuffle) {
        return true;
    }
    m_tracks = std::move(tracks);
    m_shuffle = shuffle;
    m_order = playlistOrder(static_cast<int>(m_tracks.size()), m_shuffle, m_seed);
    m_position = 0;
    const int index = m_tracks.indexOf(playing);
    if (index < 0) {
        return false;
    }
    const auto found = std::find(m_order.begin(), m_order.end(), index);
    m_position = static_cast<int>(found - m_order.begin());
    return true;
}

QString trackTitle(const QString& file)
{
    return QFileInfo(file).completeBaseName();
}

} // namespace fusion::application
