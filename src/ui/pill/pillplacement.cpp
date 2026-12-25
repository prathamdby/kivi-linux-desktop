#include "ui/pill/pillplacement.h"

#include "core/timings.h"
#include "ui/pill/pillgeometry.h"

#include <QDateTime>
#include <QtGlobal>

namespace kivi::ui::pill {

PillPlacement::PillPlacement(QObject *parent) : QObject(parent), m_returnTimer(this) {
    m_doubleClickMs = Kivi::kTimings.ui.pillDoubleClick;
    m_returnTimer.setInterval(Kivi::kTimings.ui.pillMotionFrame);
    connect(&m_returnTimer, &QTimer::timeout, this, &PillPlacement::sampleReturn);
}

QSize PillPlacement::windowSize() const {
    return kivi::ui::pill::windowSize(m_scale);
}

QPointF PillPlacement::orbCenter() const {
    return orbCenterForTopLeft(m_topLeft, m_scale);
}

QRect PillPlacement::bodyHitRect() const {
    return kivi::ui::pill::bodyHitRect(m_scale);
}

QRect PillPlacement::handleHitRect() const {
    return kivi::ui::pill::handleHitRect(m_scale);
}

bool PillPlacement::parked() const {
    return m_hold == Hold::Parked || m_hold == Hold::ParkedPressed || m_hold == Hold::ParkedDragging;
}

bool PillPlacement::dragging() const {
    return m_hold == Hold::Dragging || m_hold == Hold::ParkedDragging;
}

bool PillPlacement::pressed() const {
    return m_hold == Hold::Pressed || m_hold == Hold::ParkedPressed || m_hold == Hold::Dragging
           || m_hold == Hold::ParkedDragging;
}

void PillPlacement::setHold(Hold hold) {
    if (hold == m_hold)
        return;
    const bool wasParked = parked();
    const bool wasDragging = dragging();
    m_hold = hold;
    if (parked() != wasParked)
        emit parkedChanged();
    if (dragging() != wasDragging)
        emit draggingChanged();
}

void PillPlacement::setReduceMotion(bool reduceMotion) {
    if (reduceMotion == m_reduceMotion)
        return;
    m_reduceMotion = reduceMotion;
    emit reduceMotionChanged();
    if (reduceMotion && m_returnTimer.isActive())
        sampleReturn();
}

void PillPlacement::setDoubleClickMs(int milliseconds) {
    const int next = qMax(Kivi::kTimings.ui.pillDoubleClickFloor, milliseconds);
    if (next == m_doubleClickMs)
        return;
    m_doubleClickMs = next;
    emit doubleClickMsChanged();
}

void PillPlacement::setPosition(const QString &position) {
    const QString next = normalizePosition(position);
    if (next == m_position)
        return;
    m_position = next;
    emit positionChanged();
    stopReturn();
    const bool wasParked = parked();
    setHold(Hold::Docked);
    if (wasParked)
        emit originCleared();
    dock();
}

void PillPlacement::setMovable(bool movable) {
    if (movable == m_movable)
        return;
    m_movable = movable;
    emit movableChanged();
    if (movable)
        return;
    stopReturn();
    setHold(Hold::Docked);
    emit originCleared();
    dock();
}

void PillPlacement::setScale(double scale) {
    const double next = clampScale(scale);
    if (qFuzzyCompare(next, m_scale))
        return;
    const bool held = dragging() || parked();
    const QPointF center = orbCenter();
    m_scale = next;
    emit scaleChanged();
    if (held && m_workArea.isValid()) {
        const QPointF clamped = clampOrbCenter(center, m_workArea, m_scale);
        const QPoint topLeft = windowTopLeftForCenter(clamped, m_scale);
        if (dragging())
            m_gesture.dragStartTopLeft += topLeft - m_topLeft;
        m_topLeft = topLeft;
    } else {
        stopReturn();
        m_topLeft = dockWindowTopLeft(m_position, m_workArea, m_scale);
    }
    emit geometryChanged();
}

void PillPlacement::setWorkArea(const QRect &workArea) {
    if (workArea == m_workArea)
        return;
    m_workArea = workArea;
    emit workAreaChanged();
    if (!m_workArea.isValid())
        return;
    if (dragging() || parked())
        holdWhereItIs();
    else {
        stopReturn();
        setTopLeft(dockWindowTopLeft(m_position, m_workArea, m_scale));
    }
}

void PillPlacement::restoreOrigin(int x, int y) {
    if (!m_movable || !m_workArea.isValid())
        return;
    stopReturn();
    const QPointF center = clampOrbCenter(QPointF(x, y), m_workArea, m_scale);
    const QPoint next = windowTopLeftForCenter(center, m_scale);
    setHold(Hold::Parked);
    setTopLeft(next);
}

void PillPlacement::restoreToDock() {
    beginDockReturn(false);
}

void PillPlacement::press(const QPoint &globalPos, bool onHandle) {
    if (!onHandle) {
        m_gesture.handlePressAt.reset();
        return;
    }
    if (!m_movable)
        return;
    const qint64 now = nowMs();
    if (m_gesture.handlePressAt && now >= *m_gesture.handlePressAt
        && now - *m_gesture.handlePressAt <= m_doubleClickMs) {
        m_gesture.handlePressAt.reset();
        beginDockReturn(true);
        return;
    }
    if (m_hold == Hold::Returning || m_hold == Hold::ReturningPressed) {
        m_gesture.handlePressAt = now;
        m_gesture.pressStart = globalPos;
        setHold(Hold::ReturningPressed);
        return;
    }
    stopReturn();
    m_gesture.handlePressAt = now;
    setHold(parked() ? Hold::ParkedPressed : Hold::Pressed);
    m_gesture.pressStart = globalPos;
    m_gesture.dragStartTopLeft = m_topLeft;
}

void PillPlacement::move(const QPoint &globalPos) {
    if (m_hold == Hold::ReturningPressed) {
        const QPoint delta = globalPos - m_gesture.pressStart;
        if (qAbs(delta.x()) <= dragThreshold && qAbs(delta.y()) <= dragThreshold)
            return;
        m_gesture.handlePressAt.reset();
        m_gesture.dragStartTopLeft = m_topLeft;
        m_gesture.pressStart = globalPos;
        m_returnTimer.stop();
        setHold(Hold::Dragging);
        applyDrag(globalPos);
        return;
    }
    if (!pressed())
        return;
    const QPoint delta = globalPos - m_gesture.pressStart;
    if (!dragging()) {
        if (qAbs(delta.x()) <= dragThreshold && qAbs(delta.y()) <= dragThreshold)
            return;
        m_gesture.handlePressAt.reset();
        setHold(parked() ? Hold::ParkedDragging : Hold::Dragging);
    }
    applyDrag(globalPos);
}

void PillPlacement::release(const QPoint &globalPos) {
    if (m_hold == Hold::ReturningPressed) {
        setHold(Hold::Returning);
        return;
    }
    if (!pressed())
        return;
    if (!dragging()) {
        setHold(parked() ? Hold::Parked : Hold::Docked);
        return;
    }
    applyDrag(globalPos);
    setHold(Hold::Parked);
    const QPointF center = orbCenter();
    emit originSaved(qRound(center.x()), qRound(center.y()));
}

void PillPlacement::cancelDrag() {
    if (m_hold == Hold::ReturningPressed) {
        setHold(Hold::Returning);
        return;
    }
    if (!pressed() && !dragging())
        return;
    const bool wasDragging = dragging();
    const bool wasParked = parked();
    if (wasDragging)
        setTopLeft(m_gesture.dragStartTopLeft);
    setHold(wasParked ? Hold::Parked : Hold::Docked);
}

void PillPlacement::setTopLeft(const QPoint &topLeft) {
    if (topLeft == m_topLeft)
        return;
    m_topLeft = topLeft;
    emit geometryChanged();
}

void PillPlacement::dock() {
    const QPoint next = dockWindowTopLeft(m_position, m_workArea, m_scale);
    if (next == m_topLeft && !m_workArea.isValid())
        return;
    setTopLeft(next);
}

void PillPlacement::clampParked() {
    holdWhereItIs();
}

void PillPlacement::holdWhereItIs() {
    const QPointF center = clampOrbCenter(orbCenter(), m_workArea, m_scale);
    const QPoint next = windowTopLeftForCenter(center, m_scale);
    if (dragging())
        m_gesture.dragStartTopLeft += next - m_topLeft;
    setTopLeft(next);
}

void PillPlacement::beginDockReturn(bool animate) {
    const bool glide = animate && parked() && !m_reduceMotion && m_workArea.isValid();
    const QPoint from = m_topLeft;
    const bool wasParked = parked();
    setHold(glide ? Hold::Returning : Hold::Docked);
    if (wasParked)
        emit originCleared();
    if (!glide) {
        stopReturn();
        dock();
        return;
    }
    m_gesture.returnFrom = from;
    m_gesture.returnStartMs = nowMs();
    if (!m_returnTimer.isActive())
        m_returnTimer.start();
    sampleReturn();
}

void PillPlacement::stopReturn() {
    m_returnTimer.stop();
    if (m_hold == Hold::Returning || m_hold == Hold::ReturningPressed)
        setHold(Hold::Docked);
}

void PillPlacement::sampleReturn() {
    const bool gliding = m_hold == Hold::Returning || m_hold == Hold::ReturningPressed;
    if (!m_returnTimer.isActive() || !gliding)
        return;
    const QPoint to = dockWindowTopLeft(m_position, m_workArea, m_scale);
    const double elapsed = static_cast<double>(nowMs() - m_gesture.returnStartMs);
    const double t = elapsed / Kivi::kTimings.ui.pillDockReturn;
    if (t >= 1.0 || m_reduceMotion) {
        const bool held = m_hold == Hold::ReturningPressed;
        m_returnTimer.stop();
        if (held)
            m_gesture.dragStartTopLeft = to;
        setHold(held ? Hold::Pressed : Hold::Docked);
        setTopLeft(to);
        return;
    }
    const double clamped = qBound(0.0, t, 1.0);
    const double eased = clamped * clamped * (3.0 - 2.0 * clamped);
    setTopLeft(QPoint(qRound(m_gesture.returnFrom.x() + (to.x() - m_gesture.returnFrom.x()) * eased),
                      qRound(m_gesture.returnFrom.y() + (to.y() - m_gesture.returnFrom.y()) * eased)));
}

void PillPlacement::applyDrag(const QPoint &globalPos) {
    const QPoint delta = globalPos - m_gesture.pressStart;
    const QPoint candidate = m_gesture.dragStartTopLeft + delta;
    const QPointF center = orbCenterForTopLeft(candidate, m_scale);
    const QPointF clamped = clampOrbCenter(center, m_workArea, m_scale);
    setTopLeft(windowTopLeftForCenter(clamped, m_scale));
}

qint64 PillPlacement::nowMs() const {
    return QDateTime::currentMSecsSinceEpoch();
}

} // namespace kivi::ui::pill
