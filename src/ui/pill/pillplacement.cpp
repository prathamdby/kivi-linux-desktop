#include "ui/pill/pillplacement.h"

#include "ui/pill/pillgeometry.h"

#include <QDateTime>
#include <QtGlobal>

PillPlacement::PillPlacement(QObject *parent)
    : QObject(parent), m_clock([] { return QDateTime::currentMSecsSinceEpoch(); }) {}

QSize PillPlacement::windowSize() const {
    return Kivi::Pill::windowSize(m_scale);
}

QPointF PillPlacement::orbCenter() const {
    return Kivi::Pill::orbCenterForTopLeft(m_topLeft, m_scale);
}

QRect PillPlacement::bodyHitRect() const {
    return Kivi::Pill::bodyHitRect(m_scale);
}

QRect PillPlacement::handleHitRect() const {
    return Kivi::Pill::handleHitRect(m_scale);
}

void PillPlacement::setClock(std::function<qint64()> clock) {
    m_clock = clock ? std::move(clock)
                    : std::function<qint64()>([] { return QDateTime::currentMSecsSinceEpoch(); });
}

void PillPlacement::setDoubleClickMs(int milliseconds) {
    const int next = qMax(200, milliseconds);
    if (next == m_doubleClickMs)
        return;
    m_doubleClickMs = next;
    emit doubleClickMsChanged();
}

void PillPlacement::setPosition(const QString &position) {
    const QString next = Kivi::Pill::normalizePosition(position);
    const bool changed = next != m_position;
    m_position = next;
    if (changed)
        emit positionChanged();
    m_pressed = false;
    if (m_dragging) {
        m_dragging = false;
        emit draggingChanged();
    }
    if (m_parked) {
        m_parked = false;
        emit parkedChanged();
        emit originCleared();
    }
    dock();
}

void PillPlacement::setMovable(bool movable) {
    if (movable == m_movable)
        return;
    m_movable = movable;
    emit movableChanged();
    if (movable)
        return;
    m_pressed = false;
    if (m_dragging) {
        m_dragging = false;
        emit draggingChanged();
    }
    if (m_parked) {
        m_parked = false;
        emit parkedChanged();
    }
    emit originCleared();
    dock();
}

void PillPlacement::setScale(double scale) {
    const double next = Kivi::Pill::clampScale(scale);
    if (qFuzzyCompare(next, m_scale))
        return;
    const QPointF parkedCenter = orbCenter();
    m_scale = next;
    emit scaleChanged();
    if (m_parked && m_workArea.isValid()) {
        const QPointF center = Kivi::Pill::clampOrbCenter(parkedCenter, m_workArea, m_scale);
        m_topLeft = Kivi::Pill::windowTopLeftForCenter(center, m_scale);
    } else {
        m_topLeft = Kivi::Pill::dockWindowTopLeft(m_position, m_workArea, m_scale);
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
    if (m_parked) {
        clampParked();
    } else {
        setTopLeft(Kivi::Pill::dockWindowTopLeft(m_position, m_workArea, m_scale));
    }
}

void PillPlacement::restoreOrigin(int x, int y) {
    if (!m_movable || !m_workArea.isValid())
        return;
    m_pressed = false;
    if (m_dragging) {
        m_dragging = false;
        emit draggingChanged();
    }
    const QPointF center = Kivi::Pill::clampOrbCenter(QPointF(x, y), m_workArea, m_scale);
    const QPoint next = Kivi::Pill::windowTopLeftForCenter(center, m_scale);
    if (!m_parked) {
        m_parked = true;
        emit parkedChanged();
    }
    setTopLeft(next);
}

void PillPlacement::restoreToDock() {
    m_pressed = false;
    if (m_dragging) {
        m_dragging = false;
        emit draggingChanged();
    }
    if (m_parked) {
        m_parked = false;
        emit parkedChanged();
        emit originCleared();
    }
    dock();
}

void PillPlacement::press(const QPoint &globalPos, bool onHandle) {
    if (!onHandle) {
        m_lastHandlePressValid = false;
        m_pressed = false;
        return;
    }
    if (!m_movable)
        return;
    const qint64 now = nowMs();
    if (m_lastHandlePressValid && now >= m_lastHandlePressMs
        && now - m_lastHandlePressMs <= m_doubleClickMs) {
        m_lastHandlePressValid = false;
        restoreToDock();
        return;
    }
    m_lastHandlePressMs = now;
    m_lastHandlePressValid = true;
    m_pressed = true;
    m_dragging = false;
    m_pressStart = globalPos;
    m_dragStartTopLeft = m_topLeft;
}

void PillPlacement::move(const QPoint &globalPos) {
    if (!m_pressed)
        return;
    const QPoint delta = globalPos - m_pressStart;
    if (!m_dragging) {
        if (qAbs(delta.x()) <= Kivi::Pill::dragThreshold
            && qAbs(delta.y()) <= Kivi::Pill::dragThreshold)
            return;
        m_dragging = true;
        emit draggingChanged();
    }
    applyDrag(globalPos);
}

void PillPlacement::release(const QPoint &globalPos) {
    if (!m_pressed)
        return;
    m_pressed = false;
    if (!m_dragging)
        return;
    applyDrag(globalPos);
    m_dragging = false;
    emit draggingChanged();
    if (!m_parked) {
        m_parked = true;
        emit parkedChanged();
    }
    const QPointF center = orbCenter();
    emit originSaved(qRound(center.x()), qRound(center.y()));
}

void PillPlacement::cancelDrag() {
    if (!m_pressed && !m_dragging)
        return;
    const bool wasDragging = m_dragging;
    m_pressed = false;
    m_dragging = false;
    if (wasDragging) {
        emit draggingChanged();
        setTopLeft(m_dragStartTopLeft);
    }
}

void PillPlacement::setTopLeft(const QPoint &topLeft) {
    if (topLeft == m_topLeft)
        return;
    m_topLeft = topLeft;
    emit geometryChanged();
}

void PillPlacement::dock() {
    const QPoint next = Kivi::Pill::dockWindowTopLeft(m_position, m_workArea, m_scale);
    if (next == m_topLeft && !m_workArea.isValid())
        return;
    setTopLeft(next);
}

void PillPlacement::clampParked() {
    const QPointF center = Kivi::Pill::clampOrbCenter(orbCenter(), m_workArea, m_scale);
    setTopLeft(Kivi::Pill::windowTopLeftForCenter(center, m_scale));
}

void PillPlacement::applyDrag(const QPoint &globalPos) {
    const QPoint delta = globalPos - m_pressStart;
    const QPoint candidate = m_dragStartTopLeft + delta;
    const QPointF center = Kivi::Pill::orbCenterForTopLeft(candidate, m_scale);
    const QPointF clamped = Kivi::Pill::clampOrbCenter(center, m_workArea, m_scale);
    setTopLeft(Kivi::Pill::windowTopLeftForCenter(clamped, m_scale));
}

qint64 PillPlacement::nowMs() const {
    return m_clock();
}
