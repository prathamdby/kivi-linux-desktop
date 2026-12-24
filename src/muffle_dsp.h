#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Kivi::MuffleDsp {

// Small stereo muffle processor: bypass when idle, then sweep into a 4th-order
// low-pass with a low-shelf bass lift. Keeps the beat and bass audible while
// taking the treble out of music during dictation.
class Processor {
public:
    explicit Processor(double sampleRate = 48000.0)
        : m_sampleRate(sampleRate > 0.0 ? sampleRate : 48000.0) {}

    void reset() {
        m_duck = 0.0f;
        m_rampStart = 0.0f;
        m_target = 0.0f;
        m_rampProgress = 0.0f;
        m_bypass = true;
        m_shelfL = m_shelfR = Biquad{};
        m_lowPass1L = m_lowPass1R = Biquad{};
        m_lowPass2L = m_lowPass2R = Biquad{};
        m_lowPass3L = m_lowPass3R = Biquad{};
        m_dcL = m_dcR = 0.0f;
        m_lastInL = m_lastInR = 0.0f;
    }

    // Starts the filter closed from a clean state. Called when the control
    // file transitions to active so every take begins with the same sweep.
    void trigger() {
        m_duck = 0.0f;
        m_rampStart = 0.0f;
        m_target = 1.0f;
        m_rampProgress = 0.0f;
        m_bypass = false;
        m_shelfL = m_shelfR = Biquad{};
        m_lowPass1L = m_lowPass1R = Biquad{};
        m_lowPass2L = m_lowPass2R = Biquad{};
        m_lowPass3L = m_lowPass3R = Biquad{};
        m_dcL = m_dcR = 0.0f;
        m_lastInL = m_lastInR = 0.0f;
    }

    void release() {
        if (m_target <= 0.0f && (m_bypass || m_rampProgress >= 1.0f))
            return;
        m_rampStart = m_duck;
        m_target = 0.0f;
        m_rampProgress = 0.0f;
    }

    bool isBypassed() const { return m_bypass; }
    float duck() const { return m_duck; }

    void process(const float *inL, const float *inR, float *outL, float *outR,
                 unsigned long frames) {
        if (!inL || !inR || !outL || !outR || frames == 0)
            return;
        if (m_bypass) {
            for (unsigned long i = 0; i < frames; ++i) {
                outL[i] = inL[i];
                outR[i] = inR[i];
            }
            if (m_target <= 0.0f)
                return;
            m_bypass = false;
        }

        const float duration = m_target >= m_rampStart ? kAttackSeconds : kReleaseSeconds;
        const float step = static_cast<float>(1.0 / (m_sampleRate * duration));
        constexpr int kControlInterval = 32;
        unsigned long sinceControl = 0;

        for (unsigned long i = 0; i < frames; ++i) {
            if (m_rampProgress < 1.0f || m_duck != m_target) {
                m_rampProgress = std::min(1.0f, m_rampProgress + step);
                const float eased = m_rampProgress * m_rampProgress
                                    * (3.0f - 2.0f * m_rampProgress);
                m_duck = m_rampStart + (m_target - m_rampStart) * eased;
            }
            if (sinceControl == 0)
                configure(m_duck);
            if (++sinceControl >= kControlInterval)
                sinceControl = 0;

            const float dryL = inL[i];
            const float dryR = inR[i];
            float left = dryL;
            float right = dryR;

            // Gentle subsonic/DC blocker before the bass shelf.
            const float dcL = left - m_lastInL + 0.995f * m_dcL;
            const float dcR = right - m_lastInR + 0.995f * m_dcR;
            m_lastInL = left;
            m_lastInR = right;
            m_dcL = dcL;
            m_dcR = dcR;
            left = dcL;
            right = dcR;

            left = m_shelfL.process(left);
            right = m_shelfR.process(right);
            left = m_lowPass3L.process(m_lowPass2L.process(m_lowPass1L.process(left)));
            right = m_lowPass3R.process(m_lowPass2R.process(m_lowPass1R.process(right)));

            const float wetL = std::tanh(left) * kOutputGain;
            const float wetR = std::tanh(right) * kOutputGain;
            // Crossfade dry -> wet with the same ramp as the filter sweep so
            // takes never start or end with a gain step.
            outL[i] = dryL + (wetL - dryL) * m_duck;
            outR[i] = dryR + (wetR - dryR) * m_duck;
        }

        if (m_target <= 0.0f && m_rampProgress >= 1.0f) {
            m_duck = 0.0f;
            m_bypass = true;
            m_shelfL = m_shelfR = Biquad{};
            m_lowPass1L = m_lowPass1R = Biquad{};
            m_lowPass2L = m_lowPass2R = Biquad{};
            m_lowPass3L = m_lowPass3R = Biquad{};
            m_dcL = m_dcR = 0.0f;
        }
    }

private:
    struct Biquad {
        float b0 = 1.0f;
        float b1 = 0.0f;
        float b2 = 0.0f;
        float a1 = 0.0f;
        float a2 = 0.0f;
        float z1 = 0.0f;
        float z2 = 0.0f;

        float process(float x) {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        void set(float nb0, float nb1, float nb2, float na1, float na2) {
            b0 = nb0;
            b1 = nb1;
            b2 = nb2;
            a1 = na1;
            a2 = na2;
        }
    };

    static constexpr float kAttackSeconds = 0.42f;
    static constexpr float kReleaseSeconds = 0.48f;
    static constexpr float kMinCutoffHz = 460.0f;
    static constexpr float kMaxCutoffHz = 20000.0f;
    static constexpr float kBassShelfHz = 115.0f;
    static constexpr float kBassGainDb = 4.0f;
    static constexpr float kOutputGain = 0.3f;

    void configure(float duck) {
        const double d = std::clamp(static_cast<double>(duck), 0.0, 1.0);
        const double cutoff = kMaxCutoffHz
                              * std::pow(kMinCutoffHz / kMaxCutoffHz, d);
        configureShelf(static_cast<double>(kBassGainDb) * d);
        configureLowPass(cutoff);
    }

    void configureShelf(double gainDb) {
        if (gainDb < 0.0001) {
            m_shelfL.set(1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
            m_shelfR.set(1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
            return;
        }
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w0 = 2.0 * kPi * kBassShelfHz / m_sampleRate;
        const double cosW = std::cos(w0);
        const double sinW = std::sin(w0);
        const double alpha = sinW / (2.0 * 0.70710678);
        const double sqrtA = std::sqrt(a);
        const double b0 = a * ((a + 1.0) - (a - 1.0) * cosW + 2.0 * sqrtA * alpha);
        const double b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cosW);
        const double b2 = a * ((a + 1.0) - (a - 1.0) * cosW - 2.0 * sqrtA * alpha);
        const double a0 = (a + 1.0) + (a - 1.0) * cosW + 2.0 * sqrtA * alpha;
        const double a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cosW);
        const double a2 = (a + 1.0) + (a - 1.0) * cosW - 2.0 * sqrtA * alpha;
        m_shelfL.set(static_cast<float>(b0 / a0), static_cast<float>(b1 / a0),
                     static_cast<float>(b2 / a0), static_cast<float>(a1 / a0),
                     static_cast<float>(a2 / a0));
        m_shelfR.set(m_shelfL.b0, m_shelfL.b1, m_shelfL.b2, m_shelfL.a1, m_shelfL.a2);
    }

    void configureLowPass(double cutoff) {
        const double w0 = 2.0 * kPi * std::clamp(cutoff, 20.0, m_sampleRate * 0.45)
                          / m_sampleRate;
        const double cosW = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * 0.70710678);
        const double b0 = (1.0 - cosW) * 0.5;
        const double b1 = 1.0 - cosW;
        const double b2 = (1.0 - cosW) * 0.5;
        const double a0 = 1.0 + alpha;
        const double a1 = -2.0 * cosW;
        const double a2 = 1.0 - alpha;
        const float nb0 = static_cast<float>(b0 / a0);
        const float nb1 = static_cast<float>(b1 / a0);
        const float nb2 = static_cast<float>(b2 / a0);
        const float na1 = static_cast<float>(a1 / a0);
        const float na2 = static_cast<float>(a2 / a0);
        m_lowPass1L.set(nb0, nb1, nb2, na1, na2);
        m_lowPass1R.set(nb0, nb1, nb2, na1, na2);
        m_lowPass2L.set(nb0, nb1, nb2, na1, na2);
        m_lowPass2R.set(nb0, nb1, nb2, na1, na2);
        m_lowPass3L.set(nb0, nb1, nb2, na1, na2);
        m_lowPass3R.set(nb0, nb1, nb2, na1, na2);
    }

    static constexpr double kPi = 3.14159265358979323846;

    double m_sampleRate = 48000.0;
    float m_rampStart = 0.0f;
    float m_target = 0.0f;
    float m_duck = 0.0f;
    float m_rampProgress = 0.0f;
    bool m_bypass = true;
    Biquad m_shelfL;
    Biquad m_shelfR;
    Biquad m_lowPass1L;
    Biquad m_lowPass1R;
    Biquad m_lowPass2L;
    Biquad m_lowPass2R;
    Biquad m_lowPass3L;
    Biquad m_lowPass3R;
    float m_dcL = 0.0f;
    float m_dcR = 0.0f;
    float m_lastInL = 0.0f;
    float m_lastInR = 0.0f;
};

} // namespace Kivi::MuffleDsp
