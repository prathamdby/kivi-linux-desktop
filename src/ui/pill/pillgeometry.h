#pragma once

#include <QJsonValue>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>
#include <QtGlobal>

#include <cmath>
#include <optional>

namespace kivi::ui::pill {

inline constexpr double minScale = 0.8;
inline constexpr double maxScale = 1.6;
inline constexpr double defaultScale = 1.3;

inline constexpr int glowMargin = 8;
inline constexpr int handleReach = 25;
inline constexpr int handleGap = 15;
inline constexpr int handleHalfWidth = 14;
inline constexpr int handleHalfHeight = 10;
inline constexpr int dragThreshold = 4;
inline constexpr double signExtra = 16.0;
inline constexpr double dockTopY = 40.0;
inline constexpr double dockBottomY = 24.0;
inline constexpr double clampSideMargin = 40.0;
inline constexpr double clampVerticalMargin = 24.0;
inline constexpr double maxOrigin = 1000000.0;

inline double clampScale(double scale) {
    return std::isfinite(scale) ? qBound(minScale, scale, maxScale) : defaultScale;
}

inline double restWidth(double scale) { return 39.0 * clampScale(scale); }
inline double restHeight(double scale) { return 15.0 * clampScale(scale); }
inline double restRadius(double scale) { return 7.5 * clampScale(scale); }
inline double takeWidth(double scale) { return 57.0 * clampScale(scale); }
inline double takeHeight(double scale) { return 18.0 * clampScale(scale); }
inline double takeRadius(double scale) { return 9.0 * clampScale(scale); }

// The talking mic end is the widest body. The window holds that body, a glow
// margin on each side, and the drag handle above the pill. The body stays centred.
inline double widestBody(double scale) {
    const double bounded = clampScale(scale);
    return takeWidth(bounded) + signExtra * bounded;
}

inline QSize windowSize(double scale) {
    const double bounded = clampScale(scale);
    return QSize(qRound(widestBody(bounded)) + 2 * glowMargin,
                 qRound(takeHeight(bounded)) + handleReach + glowMargin);
}

inline QPointF bodyCenterInWindow(double scale) {
    const double bounded = clampScale(scale);
    const QSize size = windowSize(bounded);
    return QPointF(size.width() / 2.0, handleReach + qRound(18.0 * bounded) / 2.0);
}

inline QRect bodyHitRect(double scale) {
    const QSize size = windowSize(scale);
    return QRect(glowMargin, handleReach, size.width() - 2 * glowMargin,
                 size.height() - handleReach - glowMargin);
}

inline QRect handleHitRect(double scale) {
    const QSize size = windowSize(scale);
    return QRect(qRound(size.width() / 2.0 - handleHalfWidth), 0, 2 * handleHalfWidth,
                 2 * handleHalfHeight);
}

inline QString normalizePosition(const QString &position) {
    return position == QLatin1String("top") ? QStringLiteral("top") : QStringLiteral("bottom");
}

inline QPoint dockWindowTopLeft(const QString &position, const QRect &workArea, double scale) {
    const QSize size = windowSize(scale);
    if (!workArea.isValid())
        return QPoint(0, 0);
    const int right = workArea.x() + workArea.width();
    const int bottom = workArea.y() + workArea.height();
    const QPointF body = bodyCenterInWindow(scale);
    const int x = qBound(workArea.x(), workArea.x() + (workArea.width() - size.width()) / 2,
                         qMax(workArea.x(), right - size.width()));
    const double anchorY = normalizePosition(position) == QLatin1String("top")
                               ? workArea.y() + dockTopY
                               : bottom - dockBottomY;
    const int y = qBound(workArea.y(), qRound(anchorY - body.y()),
                         qMax(workArea.y(), bottom - size.height()));
    return QPoint(x, y);
}

inline QPointF orbCenterForTopLeft(const QPoint &topLeft, double scale) {
    const QPointF body = bodyCenterInWindow(scale);
    return QPointF(topLeft.x() + body.x(), topLeft.y() + body.y());
}

inline QPoint windowTopLeftForCenter(const QPointF &center, double scale) {
    const QPointF body = bodyCenterInWindow(scale);
    return QPoint(qRound(center.x() - body.x()), qRound(center.y() - body.y()));
}

// Keeps the whole window inside the work area. Side and vertical insets are
// minimums, so a wider window asks for more room.
inline QPointF clampOrbCenter(const QPointF &center, const QRect &workArea, double scale) {
    if (!workArea.isValid())
        return center;
    const double bounded = clampScale(scale);
    const QSize size = windowSize(bounded);
    const QPointF body = bodyCenterInWindow(bounded);
    const double marginX = qMax(clampSideMargin, size.width() / 2.0);
    const double marginTop = qMax(clampVerticalMargin, body.y());
    const double marginBottom = qMax(clampVerticalMargin, size.height() - body.y());
    const double left = workArea.x();
    const double top = workArea.y();
    const double right = left + workArea.width();
    const double bottom = top + workArea.height();
    const double x = qBound(left + marginX, center.x(), qMax(left + marginX, right - marginX));
    const double y = qBound(top + marginTop, center.y(), qMax(top + marginTop, bottom - marginBottom));
    return QPointF(x, y);
}

inline std::optional<QPoint> parseSavedOrigin(const QJsonValue &x, const QJsonValue &y) {
    if (!x.isDouble() || !y.isDouble())
        return std::nullopt;
    const double px = x.toDouble();
    const double py = y.toDouble();
    if (!std::isfinite(px) || !std::isfinite(py) || std::fabs(px) > maxOrigin
        || std::fabs(py) > maxOrigin)
        return std::nullopt;
    return QPoint(qRound(px), qRound(py));
}

} // namespace kivi::ui::pill
