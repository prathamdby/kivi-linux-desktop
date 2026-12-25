#pragma once

#include <QByteArray>

namespace kivi::audio {

// Adds the channels of interleaved s16le frames and clamps the sum, so one
// live input among several keeps its level. `frames` holds whole frames only.
QByteArray mixToMono(const QByteArray &frames, int channels);

} // namespace kivi::audio
