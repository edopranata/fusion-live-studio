#pragma once

#include "application/input_definition.h"

#include <QImage>

#include <gst/gst.h>

#include <complex>
#include <vector>

namespace fusion::media {

// Draws the picture of a sound (application::SoundPicture) frame by frame: the spectrum
// (FFT of the newest samples, in bands from 40 Hz to 16 kHz on a log scale) rises at once
// and falls slowly, its peaks hold and then fall, as on an equalizer display. Not thread
// safe: one drawer per element, used on its streaming thread.
class SoundPictureDrawer {
public:
    static constexpr int kWindow = 2048; // samples of the spectrum

    // samples: the sound that came since the last frame, interleaved floats (-1..1), 1 or 2
    // channels; the drawer keeps the last kWindow of them. Fills the whole frame; a frame
    // with alpha (Format_ARGB32) keeps a transparent background.
    void draw(QImage& frame, application::SoundPicture style, const float* samples, int frames, int channels,
              int rate);

    // Levels 0..1 of the bands of the last drawn frame (for the tests).
    [[nodiscard]] const std::vector<float>& levels() const { return m_levels; }

private:
    void keep(const float* samples, int frames, int channels);
    void analyse(int rate, int bands, float seconds);
    void drawLedBars(QImage& frame);
    void drawBars(QImage& frame);
    void drawMirrorBars(QImage& frame);
    void drawDots(QImage& frame);
    void drawCircle(QImage& frame);
    void drawNeonWaves(QImage& frame);
    void drawWaves(QImage& frame);

    std::vector<float> m_history; // mono, the newest last
    std::vector<std::complex<float>> m_fft;
    std::vector<float> m_window;
    std::vector<float> m_levels;
    std::vector<float> m_peaks;
    std::vector<float> m_peakHold; // seconds the peak stays
    float m_hue = 0;   // Circle, Waves: turns slowly
    float m_clock = 0; // seconds of sound drawn (NeonWaves move with it)
    application::SoundPicture m_style = application::SoundPicture::LedBars;
    QImage m_trail; // Waves: the last frame, faded under the next one
    std::vector<QImage> m_dotSprites; // Dots: the dots of each band, drawn once
    double m_dotRadius = 0;
    QImage m_glow; // NeonWaves: the glow, drawn small
};

// The element "fusionsoundpicture" (a GstAudioVisualizer: audio in, BGRx or BGRA out) that draws
// with a SoundPictureDrawer; its property "style" (an application::SoundPicture as an int)
// changes the picture while it plays. Made by makeSoundPicture; null if it cannot be.
[[nodiscard]] GstElement* makeSoundPicture(application::SoundPicture style);
[[nodiscard]] bool isSoundPicture(GstElement* element);
void setSoundPictureStyle(GstElement* element, application::SoundPicture style);

} // namespace fusion::media
