#pragma once

#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>
#include <QTimer>

#include <functional>
#include <optional>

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
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY reduceMotionChanged)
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
    bool parked() const;
    bool dragging() const;
    bool reduceMotion() const { return m_reduceMotion; }
    int doubleClickMs() const { return m_doubleClickMs; }

    void setPosition(const QString &position);
    void setMovable(bool movable);
    void setScale(double scale);
    void setWorkArea(const QRect &workArea);
    void setReduceMotion(bool reduceMotion);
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
    void reduceMotionChanged();
    void doubleClickMsChanged();
    void originSaved(int x, int y);
    void originCleared();

private:
    enum class Hold {
        Docked,
        Pressed,
        Parked,
        ParkedPressed,
        Dragging,
        ParkedDragging,
        Returning
    };

    struct Gesture {
        QPoint pressStart;
        QPoint dragStartTopLeft;
        QPoint returnFrom;
        qint64 returnStartMs = 0;
        std::optional<qint64> handlePressAt;
    };

    qint64 nowMs() const;
    bool pressed() const;
    void setHold(Hold hold);
    void dock();
    void setTopLeft(const QPoint &topLeft);
    void clampParked();
    void holdWhereItIs();
    void applyDrag(const QPoint &globalPos);
    void beginDockReturn(bool animate);
    void stopReturn();
    void sampleReturn();

    QString m_position = QStringLiteral("bottom");
    bool m_movable = true;
    double m_scale = 1.3;
    QRect m_workArea;
    QPoint m_topLeft;
    Hold m_hold = Hold::Docked;
    bool m_reduceMotion = false;
    Gesture m_gesture;
    int m_doubleClickMs = 0;
    QTimer m_returnTimer;
    std::function<qint64()> m_clock;
};
