#include "audio/downmix.h"

#include <QtEndian>
#include <algorithm>
#include <limits>

namespace kivi::audio {

QByteArray mixToMono(const QByteArray &frames, int channels) {
    if (channels == 1)
        return frames;
    using Limits = std::numeric_limits<qint16>;
    constexpr int kSampleBytes = sizeof(qint16);
    const qsizetype count = frames.size() / (channels * kSampleBytes);
    QByteArray mono(count * kSampleBytes, Qt::Uninitialized);
    const char *in = frames.constData();
    char *out = mono.data();
    for (qsizetype frame = 0; frame < count; ++frame, out += kSampleBytes) {
        int sum = 0;
        for (int channel = 0; channel < channels; ++channel, in += kSampleBytes)
            sum += qFromLittleEndian<qint16>(in);
        qToLittleEndian(static_cast<qint16>(std::clamp<int>(sum, Limits::min(), Limits::max())), out);
    }
    return mono;
}

} // namespace kivi::audio
