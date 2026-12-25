#include "gstreamer/sound_picture.h"

#include <QColor>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QRadialGradient>
#include <QtMath>

#include <gst/pbutils/gstaudiovisualizer.h>
#include <gst/video/video.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <numbers>

namespace fusion::media {

using application::SoundPicture;

namespace {

constexpr float kLowestHz = 40.0F;
constexpr float kHighestHz = 16000.0F;
constexpr float kFloorDb = -66.0F;   // level 0
constexpr float kFallPerSecond = 1.6F;
constexpr float kPeakHoldSeconds = 0.5F;
constexpr float kPeakFallPerSecond = 0.7F;

int bandsOf(SoundPicture style)
{
    switch (style) {
    case SoundPicture::LedBars: return 20;
    case SoundPicture::Bars: return 40;
    case SoundPicture::MirrorBars: return 48;
    case SoundPicture::Dots: return 32;
    case SoundPicture::Circle: return 72;
    case SoundPicture::NeonWaves: return 24;
    case SoundPicture::Waves: return 64;
    }
    return 20;
}

// In place, size a power of two.
void fft(std::vector<std::complex<float>>& data)
{
    const std::size_t n = data.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1U;
        for (; (j & bit) != 0; bit >>= 1U) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(data[i], data[j]);
        }
    }
    for (std::size_t length = 2; length <= n; length <<= 1U) {
        const float angle = -2.0F * std::numbers::pi_v<float> / static_cast<float>(length);
        const std::complex<float> step(std::cos(angle), std::sin(angle));
        for (std::size_t i = 0; i < n; i += length) {
            std::complex<float> w(1.0F, 0.0F);
            for (std::size_t k = 0; k < length / 2; ++k) {
                const std::complex<float> even = data[i + k];
                const std::complex<float> odd = data[i + k + length / 2] * w;
                data[i + k] = even + odd;
                data[i + k + length / 2] = even - odd;
                w *= step;
            }
        }
    }
}

// The LED colour of a row at height 0..1, as on a hi-fi display.
QColor ledColour(float height)
{
    if (height < 0.55F) {
        return {61, 220, 74};
    }
    if (height < 0.75F) {
        return {245, 225, 0};
    }
    if (height < 0.88F) {
        return {255, 138, 0};
    }
    return {255, 42, 42};
}

bool isTransparent(const QPaintDevice* device)
{
    return device && device->devType() == QInternal::Image && static_cast<const QImage*>(device)->hasAlphaChannel();
}

// A frame with alpha (a transparent visualizer) is cleared instead: only the picture shows.
void fillBackground(QPainter& painter, const QRectF& area, const QColor& top, const QColor& bottom)
{
    if (isTransparent(painter.device())) {
        const auto mode = painter.compositionMode();
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(area, Qt::transparent);
        painter.setCompositionMode(mode);
        return;
    }
    QLinearGradient gradient(area.topLeft(), area.bottomLeft());
    gradient.setColorAt(0, top);
    gradient.setColorAt(1, bottom);
    painter.fillRect(area, gradient);
}

QColor hueColour(float hue, float lightness = 0.55F, float alpha = 1.0F)
{
    return QColor::fromHslF(std::fmod(hue + 10.0F, 1.0F), 0.9F, lightness, alpha);
}

} // namespace

void SoundPictureDrawer::keep(const float* samples, int frames, int channels)
{
    if (m_history.size() != kWindow) {
        m_history.assign(kWindow, 0.0F);
    }
    const int count = std::min(frames, kWindow);
    const int skip = frames - count;
    std::move(m_history.begin() + count, m_history.end(), m_history.begin());
    for (int i = 0; i < count; ++i) {
        float sum = 0;
        for (int c = 0; c < channels; ++c) {
            sum += samples[static_cast<std::size_t>(skip + i) * static_cast<std::size_t>(channels) +
                           static_cast<std::size_t>(c)];
        }
        m_history[static_cast<std::size_t>(kWindow - count + i)] = sum / static_cast<float>(std::max(channels, 1));
    }
}

void SoundPictureDrawer::analyse(int rate, int bands, float seconds)
{
    if (bands <= 0) {
        m_levels.clear();
        return;
    }
    if (m_window.size() != kWindow) {
        m_window.resize(kWindow);
        for (int i = 0; i < kWindow; ++i) {
            m_window[static_cast<std::size_t>(i)] =
                0.5F - 0.5F * std::cos(2.0F * std::numbers::pi_v<float> * static_cast<float>(i) / (kWindow - 1));
        }
    }
    if (m_levels.size() != static_cast<std::size_t>(bands)) {
        m_levels.assign(static_cast<std::size_t>(bands), 0.0F);
        m_peaks.assign(static_cast<std::size_t>(bands), 0.0F);
        m_peakHold.assign(static_cast<std::size_t>(bands), 0.0F);
    }
    m_fft.resize(kWindow);
    for (std::size_t i = 0; i < kWindow; ++i) {
        m_fft[i] = {m_history[i] * m_window[i], 0.0F};
    }
    fft(m_fft);

    // A full-scale sine has the magnitude (sum of the window) / 2 = kWindow / 4.
    const float fullScale = static_cast<float>(kWindow) / 4.0F;
    const float binHz = static_cast<float>(std::max(rate, 1)) / kWindow;
    const float highest = std::min(kHighestHz, static_cast<float>(rate) / 2.0F);
    const float ratio = std::log(highest / kLowestHz);
    for (int b = 0; b < bands; ++b) {
        const float from = kLowestHz * std::exp(ratio * static_cast<float>(b) / static_cast<float>(bands));
        const float to = kLowestHz * std::exp(ratio * static_cast<float>(b + 1) / static_cast<float>(bands));
        auto first = static_cast<std::size_t>(from / binHz);
        auto last = static_cast<std::size_t>(to / binHz);
        first = std::clamp<std::size_t>(first, 1, kWindow / 2 - 1);
        last = std::clamp<std::size_t>(last, first, kWindow / 2 - 1);
        float magnitude = 0;
        for (std::size_t k = first; k <= last; ++k) {
            magnitude = std::max(magnitude, std::abs(m_fft[k]));
        }
        const float db = 20.0F * std::log10(std::max(magnitude / fullScale, 1e-6F));
        // Highs carry less energy in music: a slight lift keeps the right side alive.
        const float tilt = 9.0F * static_cast<float>(b) / static_cast<float>(bands);
        const float target = std::clamp((db + tilt - kFloorDb) / -kFloorDb, 0.0F, 1.0F);

        auto& level = m_levels[static_cast<std::size_t>(b)];
        level = target > level ? level + (target - level) * 0.7F : std::max(target, level - kFallPerSecond * seconds);
        auto& peak = m_peaks[static_cast<std::size_t>(b)];
        auto& hold = m_peakHold[static_cast<std::size_t>(b)];
        if (level >= peak) {
            peak = level;
            hold = kPeakHoldSeconds;
        } else if (hold > 0) {
            hold -= seconds;
        } else {
            peak = std::max(level, peak - kPeakFallPerSecond * seconds);
        }
    }
}

void SoundPictureDrawer::draw(QImage& frame, SoundPicture style, const float* samples, int frames, int channels,
                              int rate)
{
    if (frame.isNull()) {
        return;
    }
    if (style != m_style) {
        m_style = style;
        m_levels.clear();
        m_trail = QImage();
    }
    keep(samples, frames, channels);
    const float seconds = rate > 0 ? static_cast<float>(frames) / static_cast<float>(rate) : 0.04F;
    analyse(rate, bandsOf(style), seconds);
    m_hue = std::fmod(m_hue + seconds * 0.03F, 1.0F);
    m_clock = std::fmod(m_clock + seconds, 3600.0F);
    switch (style) {
    case SoundPicture::LedBars: drawLedBars(frame); break;
    case SoundPicture::Bars: drawBars(frame); break;
    case SoundPicture::MirrorBars: drawMirrorBars(frame); break;
    case SoundPicture::Dots: drawDots(frame); break;
    case SoundPicture::Circle: drawCircle(frame); break;
    case SoundPicture::NeonWaves: drawNeonWaves(frame); break;
    case SoundPicture::Waves: drawWaves(frame); break;
    }
}

void SoundPictureDrawer::drawLedBars(QImage& frame)
{
    QPainter painter(&frame);
    const QRectF all(0, 0, frame.width(), frame.height());
    fillBackground(painter, all, QColor(34, 16, 58), QColor(14, 6, 26));
    const int bands = static_cast<int>(m_levels.size());
    constexpr int kRows = 18;
    const QRectF area = all.adjusted(all.width() * 0.08, all.height() * 0.1, -all.width() * 0.08, -all.height() * 0.1);
    const double column = area.width() / bands;
    const double row = area.height() / kRows;
    const double gapX = column * 0.18;
    const double gapY = row * 0.22;
    painter.setPen(Qt::NoPen);
    for (int b = 0; b < bands; ++b) {
        const int lit = static_cast<int>(std::lround(m_levels[static_cast<std::size_t>(b)] * kRows));
        const int peak = std::min(kRows - 1, static_cast<int>(m_peaks[static_cast<std::size_t>(b)] * kRows));
        const double x = area.left() + b * column + gapX / 2;
        for (int r = 0; r < kRows; ++r) {
            const double y = area.bottom() - (r + 1) * row + gapY / 2;
            QColor colour = ledColour((static_cast<float>(r) + 0.5F) / kRows);
            const bool on = r < lit || (r == peak && peak > 0);
            if (!on) {
                colour.setAlphaF(0.1F);
            }
            painter.setBrush(colour);
            painter.drawRoundedRect(QRectF(x, y, column - gapX, row - gapY), 1.5, 1.5);
        }
    }
}

void SoundPictureDrawer::drawBars(QImage& frame)
{
    QPainter painter(&frame);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF all(0, 0, frame.width(), frame.height());
    fillBackground(painter, all, QColor(8, 12, 32), QColor(2, 3, 10));
    const int bands = static_cast<int>(m_levels.size());
    const QRectF area = all.adjusted(all.width() * 0.06, all.height() * 0.12, -all.width() * 0.06, -all.height() * 0.12);
    const double column = area.width() / bands;
    const double gap = column * 0.25;
    QLinearGradient gradient(area.bottomLeft(), area.topLeft());
    gradient.setColorAt(0, QColor(0, 200, 255));
    gradient.setColorAt(0.55, QColor(90, 90, 255));
    gradient.setColorAt(1, QColor(255, 60, 200));
    painter.setPen(Qt::NoPen);
    for (int b = 0; b < bands; ++b) {
        const double x = area.left() + b * column + gap / 2;
        const double height = std::max(2.0, m_levels[static_cast<std::size_t>(b)] * area.height());
        painter.setBrush(gradient);
        painter.drawRoundedRect(QRectF(x, area.bottom() - height, column - gap, height), 3, 3);
        const double peak = m_peaks[static_cast<std::size_t>(b)] * area.height();
        painter.setBrush(QColor(255, 255, 255, 220));
        painter.drawRoundedRect(QRectF(x, area.bottom() - peak - 6, column - gap, 3), 1.5, 1.5);
    }
}

void SoundPictureDrawer::drawMirrorBars(QImage& frame)
{
    QPainter painter(&frame);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF all(0, 0, frame.width(), frame.height());
    fillBackground(painter, all, QColor(6, 6, 14), QColor(16, 8, 30));
    const int bands = static_cast<int>(m_levels.size());
    const double middle = all.center().y();
    const double reach = all.height() * 0.4;
    const double left = all.width() * 0.04;
    const double column = (all.width() - 2 * left) / bands;
    const double gap = column * 0.3;
    painter.setPen(Qt::NoPen);
    for (int b = 0; b < bands; ++b) {
        const float level = m_levels[static_cast<std::size_t>(b)];
        const double half = std::max(1.5, level * reach);
        const double x = left + b * column + gap / 2;
        const QColor colour = hueColour(m_hue + static_cast<float>(b) / static_cast<float>(bands) * 0.8F);
        QLinearGradient gradient(QPointF(0, middle - half), QPointF(0, middle + half));
        QColor edge = colour;
        edge.setAlphaF(0.35F);
        gradient.setColorAt(0, edge);
        gradient.setColorAt(0.5, colour.lighter(140));
        gradient.setColorAt(1, edge);
        painter.setBrush(gradient);
        painter.drawRoundedRect(QRectF(x, middle - half, column - gap, 2 * half), (column - gap) / 2,
                                (column - gap) / 2);
    }
}

void SoundPictureDrawer::drawCircle(QImage& frame)
{
    QPainter painter(&frame);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF all(0, 0, frame.width(), frame.height());
    fillBackground(painter, all, QColor(4, 4, 12), QColor(4, 4, 12));
    const QPointF centre = all.center();
    const int bands = static_cast<int>(m_levels.size());
    float bass = 0;
    for (int b = 0; b < std::min(bands, 6); ++b) {
        bass = std::max(bass, m_levels[static_cast<std::size_t>(b)]);
    }
    const double radius = all.height() * (0.2 + 0.03 * bass);
    const double reach = all.height() * 0.24;

    QRadialGradient glow(centre, radius * 1.6);
    glow.setColorAt(0, hueColour(m_hue + 0.5F, 0.5F, 0.15F + 0.35F * bass));
    glow.setColorAt(1, QColor(0, 0, 0, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(glow);
    painter.drawEllipse(centre, radius * 1.6, radius * 1.6);

    // The spectrum once around the circle, mirrored so both halves meet at the top.
    const int spokes = bands * 2;
    const double width = 2 * std::numbers::pi * radius / spokes * 0.55;
    for (int s = 0; s < spokes; ++s) {
        const int b = s < bands ? s : spokes - 1 - s;
        const float level = m_levels[static_cast<std::size_t>(b)];
        const double angle = -std::numbers::pi / 2 + 2 * std::numbers::pi * s / spokes;
        const QPointF direction(std::cos(angle), std::sin(angle));
        const double length = 3 + level * reach;
        QPen pen(hueColour(m_hue + static_cast<float>(s) / static_cast<float>(spokes)), width, Qt::SolidLine,
                 Qt::RoundCap);
        painter.setPen(pen);
        painter.drawLine(centre + direction * radius, centre + direction * (radius + length));
    }
    painter.setPen(QPen(QColor(255, 255, 255, 60), 2));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(centre, radius - 6, radius - 6);
}

namespace {

// The dots' pictures of one band, drawn once (antialiased circles are slow to draw: a
// frame of them took 22 ms on a CI machine).
enum DotKind { kDotOff, kDotOn, kDotPeak, kDotMirror0 };
constexpr int kDotRows = 14;
constexpr int kDotMirrored = 4; // rows of the reflection under the base
constexpr int kDotKinds = kDotMirror0 + kDotMirrored;

QImage dotSprite(double radius, const QColor& colour, int kind)
{
    const int size = static_cast<int>(std::ceil(radius * 1.7)) * 2 + 2;
    QImage sprite(size, size, QImage::Format_ARGB32_Premultiplied);
    sprite.fill(Qt::transparent);
    QPainter painter(&sprite);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const QPointF centre(size / 2.0, size / 2.0);
    if (kind == kDotOff) {
        painter.setBrush(QColor(colour.red(), colour.green(), colour.blue(), 16));
    } else if (kind >= kDotMirror0) {
        QColor faded = colour;
        faded.setAlphaF(0.32F * (1.0F - static_cast<float>(kind - kDotMirror0) / kDotMirrored));
        painter.setBrush(faded);
    } else {
        QColor glow = colour;
        glow.setAlpha(55);
        painter.setBrush(glow);
        painter.drawEllipse(centre, radius * 1.7, radius * 1.7);
        painter.setBrush(kind == kDotPeak ? QColor(235, 225, 255) : colour.lighter(115));
    }
    painter.drawEllipse(centre, radius, radius);
    return sprite;
}

} // namespace

void SoundPictureDrawer::drawDots(QImage& frame)
{
    QPainter painter(&frame);
    const QRectF all(0, 0, frame.width(), frame.height());
    fillBackground(painter, all, QColor(10, 6, 24), QColor(2, 2, 8));
    const int bands = static_cast<int>(m_levels.size());
    const double left = all.width() * 0.08;
    const double column = (all.width() - 2 * left) / bands;
    const double row = std::min(column, all.height() * 0.62 / kDotRows);
    const double base = all.height() * 0.72;
    const double radius = std::min(column, row) * 0.36;
    if (m_dotRadius != radius || m_dotSprites.size() != static_cast<std::size_t>(bands * kDotKinds)) {
        m_dotRadius = radius;
        m_dotSprites.clear();
        for (int b = 0; b < bands; ++b) {
            const float along = static_cast<float>(b) / static_cast<float>(std::max(bands - 1, 1));
            const QColor colour = QColor::fromHslF(0.78F - 0.2F * along, 0.95F, 0.62F); // purple to blue
            for (int kind = 0; kind < kDotKinds; ++kind) {
                m_dotSprites.push_back(dotSprite(radius, colour, kind));
            }
        }
    }
    const auto place = [&](int band, int kind, const QPointF& centre) {
        const QImage& sprite = m_dotSprites[static_cast<std::size_t>(band * kDotKinds + kind)];
        painter.drawImage(QPointF(std::round(centre.x() - sprite.width() / 2.0),
                                  std::round(centre.y() - sprite.height() / 2.0)),
                          sprite);
    };
    for (int b = 0; b < bands; ++b) {
        const int lit = static_cast<int>(std::lround(m_levels[static_cast<std::size_t>(b)] * kDotRows));
        const int peak = std::min(kDotRows - 1, static_cast<int>(m_peaks[static_cast<std::size_t>(b)] * kDotRows));
        const double x = left + (b + 0.5) * column;
        for (int r = 0; r < kDotRows; ++r) {
            const bool on = r < lit || (r == peak && peak > 0);
            place(b, !on ? kDotOff : (r == peak && r >= lit ? kDotPeak : kDotOn), QPointF(x, base - (r + 0.5) * row));
        }
        // The reflection: the lowest lit dots, dimmer the further down.
        for (int r = 0; r < std::min(lit, kDotMirrored); ++r) {
            place(b, kDotMirror0 + r, QPointF(x, base + (r + 0.5) * row + row * 0.3));
        }
    }
}

void SoundPictureDrawer::drawNeonWaves(QImage& frame)
{
    QPainter painter(&frame);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF all(0, 0, frame.width(), frame.height());
    fillBackground(painter, all, QColor(6, 8, 22), QColor(1, 1, 6));
    const int bands = static_cast<int>(m_levels.size());
    // Loudness of the low, middle and high thirds of the spectrum.
    float parts[3] = {0, 0, 0};
    for (int b = 0; b < bands; ++b) {
        auto& part = parts[std::min(2, b * 3 / std::max(bands, 1))];
        part = std::max(part, m_levels[static_cast<std::size_t>(b)]);
    }
    struct Curve {
        float loudness;
        double cycles; // across the width
        double speed;  // turns a second
        QColor colour;
    };
    const Curve curves[] = {
        {parts[0], 1.6, 0.35, QColor(0, 220, 255)},
        {parts[1], 2.7, -0.5, QColor(190, 70, 255)},
        {parts[2], 4.1, 0.8, QColor(60, 90, 255)},
    };
    constexpr int kPoints = 120;
    const double middle = all.center().y();
    const double reach = all.height() * 0.36;
    // The glow is drawn at a quarter of the size and spread over the frame (wide antialiased
    // lines are slow: 26 ms a frame on a CI machine); only the thin lines at full size.
    constexpr int kGlowScale = 4;
    const QSize glowSize(std::max(1, frame.width() / kGlowScale), std::max(1, frame.height() / kGlowScale));
    if (m_glow.size() != glowSize) {
        m_glow = QImage(glowSize, QImage::Format_ARGB32_Premultiplied);
    }
    m_glow.fill(Qt::transparent);
    QPainter glowPainter(&m_glow);
    glowPainter.setRenderHint(QPainter::Antialiasing);
    glowPainter.scale(1.0 / kGlowScale, 1.0 / kGlowScale);
    glowPainter.setBrush(Qt::NoBrush);
    std::vector<QPainterPath> paths;
    for (const Curve& curve : curves) {
        QPainterPath path;
        const double turn = m_clock * curve.speed * 2 * std::numbers::pi;
        for (int i = 0; i < kPoints; ++i) {
            const double along = static_cast<double>(i) / (kPoints - 1);
            const double envelope = std::sin(std::numbers::pi * along); // calm at both ends
            const double wave = std::sin(2 * std::numbers::pi * curve.cycles * along + turn) * 0.75 +
                                std::sin(2 * std::numbers::pi * curve.cycles * 1.9 * along - turn * 1.3) * 0.25;
            const QPointF point(all.width() * (0.04 + 0.92 * along),
                                middle - (0.06 + 0.94 * curve.loudness) * reach * envelope * wave);
            if (i == 0) {
                path.moveTo(point);
            } else {
                path.lineTo(point);
            }
        }
        for (const auto& [width, alpha] : {std::pair{18.0, 40}, std::pair{8.0, 90}}) {
            QColor glow = curve.colour;
            glow.setAlpha(alpha);
            glowPainter.setPen(QPen(glow, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            glowPainter.drawPath(path);
        }
        paths.push_back(std::move(path));
    }
    glowPainter.end();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(all, m_glow);
    painter.setBrush(Qt::NoBrush);
    for (std::size_t c = 0; c < paths.size(); ++c) {
        painter.setPen(QPen(curves[c].colour.lighter(150), 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(paths[c]);
    }
}

void SoundPictureDrawer::drawWaves(QImage& frame)
{
    // The last picture, faded and drifting up, under the new spectrum: trails of colour.
    if (m_trail.size() != frame.size() || m_trail.format() != frame.format()) {
        m_trail = QImage(frame.size(), frame.format());
        m_trail.fill(frame.hasAlphaChannel() ? Qt::transparent : Qt::black);
    }
    {
        QPainter painter(&frame);
        fillBackground(painter, frame.rect(), Qt::black, Qt::black);
        painter.setOpacity(0.86);
        painter.drawImage(QPointF(0, -frame.height() * 0.012), m_trail);
    }
    QPainter painter(&frame);
    painter.setRenderHint(QPainter::Antialiasing);
    const int bands = static_cast<int>(m_levels.size());
    const double bottom = frame.height() * 0.9;
    const double reach = frame.height() * 0.62;
    QPainterPath path;
    path.moveTo(0, bottom);
    for (int b = 0; b < bands; ++b) {
        const double x = frame.width() * (b + 0.5) / bands;
        path.lineTo(x, bottom - m_levels[static_cast<std::size_t>(b)] * reach);
    }
    path.lineTo(frame.width(), bottom);
    path.closeSubpath();
    QLinearGradient gradient(0, 0, frame.width(), 0);
    for (int i = 0; i <= 4; ++i) {
        gradient.setColorAt(i / 4.0, hueColour(m_hue + static_cast<float>(i) * 0.18F, 0.55F, 0.55F));
    }
    painter.setPen(QPen(QColor(255, 255, 255, 200), 2));
    painter.setBrush(gradient);
    painter.drawPath(path);
    painter.end();
    m_trail = frame.copy();
}

// The element ---------------------------------------------------------------------------------

namespace {

// The picture is drawn on the sound's way to the speakers: when drawing takes more than half
// a frame's time (a slow machine), only every second frame is drawn and the other one
// repeats it, so the sound never waits for the picture.
struct Pacing {
    double averageMs = 0;
    guint64 frames = 0;
    QImage last;   // the last frame drawn, while it may be needed
    QImage canvas; // transparent frames: drawn premultiplied (Qt's fast way), then converted
};

struct FusionSoundPicture {
    GstAudioVisualizer parent;
    gint style; // atomic: set by any thread, read on the streaming thread
    SoundPictureDrawer* drawer;
    Pacing* pacing;
    GstClockTime lastPts; // of the last frame drawn
};

struct FusionSoundPictureClass {
    GstAudioVisualizerClass parent;
};

enum { kPropStyle = 1 };

GType soundPictureType();

FusionSoundPicture* asSoundPicture(gpointer object)
{
    return reinterpret_cast<FusionSoundPicture*>(object);
}

gboolean renderSoundPicture(GstAudioVisualizer* scope, GstBuffer* audio, GstVideoFrame* video)
{
    auto* self = asSoundPicture(scope);
    GstMapInfo map;
    if (!gst_buffer_map(audio, &map, GST_MAP_READ)) {
        return FALSE;
    }
    const int channels = std::max(1, GST_AUDIO_INFO_CHANNELS(&scope->ainfo));
    const int rate = GST_AUDIO_INFO_RATE(&scope->ainfo);
    const int frames = static_cast<int>(map.size / (sizeof(float) * static_cast<std::size_t>(channels)));
    // The base class draws a frame for every buffer that comes (not every frame's time), each
    // with a frame's worth of sound that overlaps the last one: only the sound since the last
    // frame is new (from the frames' times), so the bars fall at their own speed.
    int fresh = frames;
    const GstClockTime pts = GST_BUFFER_PTS(video->buffer);
    if (GST_CLOCK_TIME_IS_VALID(pts) && GST_CLOCK_TIME_IS_VALID(self->lastPts) && pts > self->lastPts) {
        fresh = static_cast<int>(std::min<guint64>(
            static_cast<guint64>(frames), gst_util_uint64_scale_int(pts - self->lastPts, rate, GST_SECOND)));
    }
    fresh = std::max(fresh, 1);
    // BGRx / BGRA bytes are Qt's (A)RGB32 words on little-endian machines; BGRA is straight
    // alpha, as GStreamer's.
    const bool alpha = GST_VIDEO_FRAME_FORMAT(video) == GST_VIDEO_FORMAT_BGRA;
    QImage frame(static_cast<uchar*>(GST_VIDEO_FRAME_PLANE_DATA(video, 0)), GST_VIDEO_FRAME_WIDTH(video),
                 GST_VIDEO_FRAME_HEIGHT(video), GST_VIDEO_FRAME_PLANE_STRIDE(video, 0),
                 alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);

    Pacing& pacing = *self->pacing;
    const int fpsN = GST_VIDEO_INFO_FPS_N(&scope->vinfo);
    const int fpsD = GST_VIDEO_INFO_FPS_D(&scope->vinfo);
    const double budgetMs = fpsN > 0 && fpsD > 0 ? 1000.0 * fpsD / fpsN : 40.0;
    ++pacing.frames;
    if (pacing.averageMs > budgetMs * 0.5 && pacing.frames % 2 == 0 && pacing.last.size() == frame.size() &&
        pacing.last.format() == frame.format()) {
        for (int y = 0; y < frame.height(); ++y) {
            std::memcpy(frame.scanLine(y), pacing.last.constScanLine(y), static_cast<std::size_t>(frame.width()) * 4);
        }
        gst_buffer_unmap(audio, &map);
        return TRUE;
    }
    self->lastPts = pts;
    const auto style = static_cast<SoundPicture>(g_atomic_int_get(&self->style));
    const auto* samples = reinterpret_cast<const float*>(map.data) +
                          static_cast<std::size_t>(frames - fresh) * static_cast<std::size_t>(channels);
    const qint64 started = g_get_monotonic_time();
    if (alpha) {
        if (pacing.canvas.size() != frame.size()) {
            pacing.canvas = QImage(frame.size(), QImage::Format_ARGB32_Premultiplied);
        }
        self->drawer->draw(pacing.canvas, style, samples, fresh, channels, rate);
        const QImage straight = pacing.canvas.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < frame.height(); ++y) {
            std::memcpy(frame.scanLine(y), straight.constScanLine(y), static_cast<std::size_t>(frame.width()) * 4);
        }
    } else {
        self->drawer->draw(frame, style, samples, fresh, channels, rate);
    }
    gst_buffer_unmap(audio, &map);
    const double tookMs = static_cast<double>(g_get_monotonic_time() - started) / 1000.0;
    pacing.averageMs = pacing.averageMs == 0 ? tookMs : pacing.averageMs * 0.9 + tookMs * 0.1;
    if (pacing.averageMs > budgetMs * 0.35) {
        pacing.last = frame.copy();
    } else if (!pacing.last.isNull()) {
        pacing.last = QImage();
    }
    return TRUE;
}

// Each frame takes the sound of its own time (rate / fps samples).
gboolean setupSoundPicture(GstAudioVisualizer* scope)
{
    const int rate = GST_AUDIO_INFO_RATE(&scope->ainfo);
    const int fpsN = GST_VIDEO_INFO_FPS_N(&scope->vinfo);
    const int fpsD = GST_VIDEO_INFO_FPS_D(&scope->vinfo);
    scope->req_spf = rate > 0 && fpsN > 0 && fpsD > 0
                         ? static_cast<guint>(gst_util_uint64_scale_int(static_cast<guint64>(rate), fpsD, fpsN))
                         : 1024U;
    asSoundPicture(scope)->lastPts = GST_CLOCK_TIME_NONE;
    return TRUE;
}

void setProperty(GObject* object, guint id, const GValue* value, GParamSpec* spec)
{
    if (id == kPropStyle) {
        g_atomic_int_set(&asSoundPicture(object)->style, g_value_get_int(value));
    } else {
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, spec);
    }
}

void getProperty(GObject* object, guint id, GValue* value, GParamSpec* spec)
{
    if (id == kPropStyle) {
        g_value_set_int(value, g_atomic_int_get(&asSoundPicture(object)->style));
    } else {
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, spec);
    }
}

gpointer parentClass = nullptr;

void finalizeSoundPicture(GObject* object)
{
    delete asSoundPicture(object)->drawer;
    delete asSoundPicture(object)->pacing;
    G_OBJECT_CLASS(parentClass)->finalize(object);
}

void initSoundPictureClass(gpointer klass, gpointer /*data*/)
{
    parentClass = g_type_class_peek_parent(klass);
    auto* objectClass = G_OBJECT_CLASS(klass);
    objectClass->set_property = setProperty;
    objectClass->get_property = getProperty;
    objectClass->finalize = finalizeSoundPicture;
    g_object_class_install_property(
        objectClass, kPropStyle,
        g_param_spec_int("style", "Style", "The picture of the sound (application::SoundPicture)", 0,
                         static_cast<int>(SoundPicture::Waves), 0,
                         static_cast<GParamFlags>(G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)));

    auto* elementClass = GST_ELEMENT_CLASS(klass);
    static GstStaticPadTemplate sinkTemplate = GST_STATIC_PAD_TEMPLATE(
        "sink", GST_PAD_SINK, GST_PAD_ALWAYS,
        GST_STATIC_CAPS("audio/x-raw, format = (string) " GST_AUDIO_NE(F32) ", layout = (string) interleaved, "
                        "rate = (int) [ 8000, 192000 ], channels = (int) [ 1, 2 ]"));
    static GstStaticPadTemplate srcTemplate =
        GST_STATIC_PAD_TEMPLATE("src", GST_PAD_SRC, GST_PAD_ALWAYS, GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGRx, BGRA }")));
    gst_element_class_add_static_pad_template(elementClass, &sinkTemplate);
    gst_element_class_add_static_pad_template(elementClass, &srcTemplate);
    gst_element_class_set_static_metadata(elementClass, "Fusion sound picture", "Visualization",
                                          "Spectrum bars, circle, line or waves of the sound",
                                          "Fusion Live Studio");
    reinterpret_cast<GstAudioVisualizerClass*>(klass)->setup = setupSoundPicture;
    reinterpret_cast<GstAudioVisualizerClass*>(klass)->render = renderSoundPicture;
}

void initSoundPicture(GTypeInstance* instance, gpointer /*klass*/)
{
    auto* self = asSoundPicture(instance);
    self->style = static_cast<gint>(SoundPicture::LedBars);
    self->drawer = new SoundPictureDrawer();
    self->pacing = new Pacing();
    self->lastPts = GST_CLOCK_TIME_NONE;
    // The drawer keeps its own window of samples; a frame needs only what came since
    // (set to a frame's time when the formats are known).
    self->parent.req_spf = 1024;
}

GType soundPictureType()
{
    static const GType type = [] {
        return g_type_register_static_simple(gst_audio_visualizer_get_type(), "FusionSoundPicture",
                                             sizeof(FusionSoundPictureClass), initSoundPictureClass,
                                             sizeof(FusionSoundPicture), initSoundPicture, static_cast<GTypeFlags>(0));
    }();
    return type;
}

constexpr auto kElementName = "fusionsoundpicture";

gboolean registerElements(GstPlugin* plugin)
{
    return gst_element_register(plugin, kElementName, GST_RANK_NONE, soundPictureType());
}

bool ensureRegistered()
{
    static std::once_flag once;
    static bool registered = false;
    std::call_once(once, [] {
        registered = gst_plugin_register_static(GST_VERSION_MAJOR, GST_VERSION_MINOR, "fusionsoundpicture",
                                                "Pictures of a sound for Fusion Live Studio", registerElements,
                                                "1.0", "GPL", "fusion", "Fusion Live Studio", "fusion-live-studio") ==
                     TRUE;
    });
    return registered;
}

} // namespace

GstElement* makeSoundPicture(SoundPicture style)
{
    if (!ensureRegistered()) {
        return nullptr;
    }
    GstElement* element = gst_element_factory_make(kElementName, nullptr);
    if (element) {
        // Every frame is drawn whole: no fading copy of the last one first.
        gst_util_set_object_arg(G_OBJECT(element), "shader", "none");
        setSoundPictureStyle(element, style);
    }
    return element;
}

bool isSoundPicture(GstElement* element)
{
    return element && G_TYPE_CHECK_INSTANCE_TYPE(element, soundPictureType());
}

void setSoundPictureStyle(GstElement* element, SoundPicture style)
{
    if (isSoundPicture(element)) {
        g_object_set(element, "style", static_cast<int>(style), nullptr);
    }
}

} // namespace fusion::media
