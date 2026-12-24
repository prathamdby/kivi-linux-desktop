#pragma once

#include <QMargins>
#include <QSize>
#include <QtGlobal>

// Shared geometry for the floating pill. The window includes an 8px glow
// margin around the 57x18 pill body scaled like Kivi's orb.
namespace KiviPill {

inline QSize windowSize(double scale) {
    const double bounded = qBound(0.8, scale, 1.6);
    return QSize(qRound(57.0 * bounded) + 16, qRound(18.0 * bounded) + 16);
}

inline QMargins layerMargins(double scale, bool top, int screenWidth) {
    const QSize size = windowSize(scale);
    const int left = qMax(0, (screenWidth - size.width()) / 2);
    if (top) {
        const int margin = qBound(0, qRound(40.0 - size.height() / 2.0), 40);
        return QMargins(left, margin, 0, 0);
    }
    const int margin = qBound(0, qRound(24.0 - size.height() / 2.0), 24);
    return QMargins(left, 0, 0, margin);
}

} // namespace KiviPill
