#pragma once

#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>

#include <functional>

// Where the pill's window sits: docked to the top or bottom of the work area,
// or parked where the drag handle left it. The window follows the geometry
// signals and forwards pointer input; no window code lives here.
class PillPlacement : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString position READ position WRITE setPosition NOTIFY positionChanged)
    Q_PROPERTY(bool movable READ movable WRITE setMovable NOTIFY movableChanged)
    Q_PROPERTY(double scale READ scale WRITE setScale NOTIFY scaleChanged)
    Q_PROPERTY(QRect workArea READ workArea WRITE setWorkArea NOTIFY workAreaChanged)
    Q_PROPERTY(QSize windowSize READ windowSize NOTIFY geometryChanged)
    Q_PROPERTY(QPoint topLeft READ topLeft NOTIFY geometryChanged)
    Q_PROPERTY(QPointF orbCenter READ orbCenter NOTIFY geometryChanged)
    Q_PROPERTY(bool parked READ parked NOTIFY parkedChanged)
    Q_PROPERTY(bool dragging READ dragging NOTIFY draggingChanged)
    Q_PROPERTY(int doubleClickMs READ doubleClickMs WRITE setDoubleClickMs NOTIFY doubleClickMsChanged)

public:
    explicit PillPlacement(QObject *parent = nullptr);

    QString position() const { return m_position; }
    bool movable() const { return m_movable; }
    double scale() const { return m_scale; }
    QRect workArea() const { return m_workArea; }
    QSize windowSize() const;
    QPoint topLeft() const { return m_topLeft; }
    QPointF orbCenter() const;
    bool parked() const { return m_parked; }
    bool dragging() const { return m_dragging; }
    int doubleClickMs() const { return m_doubleClickMs; }

    void setPosition(const QString &position);
    void setMovable(bool movable);
    void setScale(double scale);
    void setWorkArea(const QRect &workArea);
    void setDoubleClickMs(int milliseconds);

    // Restores a saved orb center. Ignored when the orb is pinned.
    Q_INVOKABLE void restoreOrigin(int x, int y);
    Q_INVOKABLE void restoreToDock();

    // Pointer events in screen coordinates. `onHandle` is true when the press
    // landed on the drag handle.
    Q_INVOKABLE void press(const QPoint &globalPos, bool onHandle);
    Q_INVOKABLE void move(const QPoint &globalPos);
    Q_INVOKABLE void release(const QPoint &globalPos);
    Q_INVOKABLE void cancelDrag();

    Q_INVOKABLE QRect bodyHitRect() const;
    Q_INVOKABLE QRect handleHitRect() const;

    void setClock(std::function<qint64()> clock);

signals:
    void positionChanged();
    void movableChanged();
    void scaleChanged();
    void workAreaChanged();
    void geometryChanged();
    void parkedChanged();
    void draggingChanged();
    void doubleClickMsChanged();
    void originSaved(int x, int y);
    void originCleared();

private:
    qint64 nowMs() const;
    void dock();
    void setTopLeft(const QPoint &topLeft);
    void clampParked();
    void applyDrag(const QPoint &globalPos);

    QString m_position = QStringLiteral("bottom");
    bool m_movable = true;
    double m_scale = 1.3;
    QRect m_workArea;
    QPoint m_topLeft;
    bool m_parked = false;
    bool m_dragging = false;
    bool m_pressed = false;
    QPoint m_pressStart;
    QPoint m_dragStartTopLeft;
    int m_doubleClickMs = 400;
    qint64 m_lastHandlePressMs = 0;
    bool m_lastHandlePressValid = false;
    std::function<qint64()> m_clock;
};
