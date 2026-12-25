// The pill's geometry, placement, drawing and settings controls.

#include <QColor>
#include <QImage>
#include <QJsonValue>
#include <QQmlContext>
#include <QQmlEngine>
#include <QAccessible>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <functional>

#include "ui/pill/pillgeometry.h"
#include "ui/pill/pillplacement.h"
#include "ui/theme.h"

#include "support/rounded_compositor.h"

using namespace kivi::ui::pill;
using kivi::ui::Theme;

namespace {

QQuickItem *findItem(QQuickItem *from, const QString &name) {
    if (from->objectName() == name)
        return from;
    for (auto *child : from->childItems()) {
        if (auto *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

bool hasText(QQuickItem *from, const QString &text) {
    if (from->inherits("QQuickText") && from->property("text").toString() == text)
        return true;
    for (auto *child : from->childItems()) {
        if (hasText(child, text))
            return true;
    }
    return false;
}

struct QmlView {
    explicit QmlView(Theme &theme)
        : view() {
        view.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        QObject::connect(view.engine(), &QQmlEngine::warnings, [this](const QList<QQmlError> &errors) {
            for (const QQmlError &error : errors)
                warnings << error.toString();
        });
    }

    bool load(const QUrl &url) {
        view.setSource(url);
        if (view.status() != QQuickView::Ready) {
            for (const QQmlError &error : view.errors())
                warnings << error.toString();
            return false;
        }
        return true;
    }

    QQuickItem *root() const { return view.rootObject(); }
    QQuickItem *item(const QString &name) const {
        return root() ? findItem(root(), name) : nullptr;
    }

    QQuickView view;
    QStringList warnings;
};

int countWhere(const QImage &image, const QRect &region, const std::function<bool(QColor)> &pred) {
    int count = 0;
    const QRect bounds = region.intersected(image.rect());
    for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
        for (int x = bounds.left(); x <= bounds.right(); ++x) {
            if (pred(image.pixelColor(x, y)))
                ++count;
        }
    }
    return count;
}

QList<QQuickItem *> buttonsUnder(QQuickItem *from) {
    QList<QQuickItem *> buttons;
    if (from->inherits("QQuickAbstractButton"))
        buttons << from;
    for (auto *child : from->childItems())
        buttons << buttonsUnder(child);
    return buttons;
}

QImage grab(QQuickView &view, const QColor &background = Qt::transparent) {
    view.setColor(background);
    view.show();
    if (!QTest::qWaitForWindowExposed(&view))
        return {};
    QTest::qWait(60);
    return view.grabWindow();
}

} // namespace

class PillTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void geometryScalesWithPillScale() {
        QCOMPARE(clampScale(0.5), 0.8);
        QCOMPARE(clampScale(2.0), 1.6);
        QCOMPARE(clampScale(std::nan("")), 1.3);
        QCOMPARE(clampScale(1.3), 1.3);
        for (double scale : {0.8, 1.0, 1.3, 1.6}) {
            QCOMPARE(restWidth(scale), 39.0 * scale);
            QCOMPARE(restHeight(scale), 15.0 * scale);
            QCOMPARE(restRadius(scale), 7.5 * scale);
            QCOMPARE(takeWidth(scale), 57.0 * scale);
            QCOMPARE(takeHeight(scale), 18.0 * scale);
            QCOMPARE(takeRadius(scale), 9.0 * scale);
            const QSize window = windowSize(scale);
            QCOMPARE(window, QSize(qRound(widestBody(scale)) + 16, qRound(18.0 * scale) + 33));
            QCOMPARE(bodyHitRect(scale), QRect(8, 25, qRound(widestBody(scale)), qRound(18.0 * scale)));
            const QRect handle = handleHitRect(scale);
            QCOMPARE(handle.size(), QSize(28, 20));
            QVERIFY(QRect(QPoint(0, 0), window).contains(handle));
            QVERIFY(QRect(QPoint(0, 0), window).contains(bodyHitRect(scale)));
        }
    }

    void docksInsideTheWorkArea() {
        const QRect workArea(0, 0, 1920, 1080);
        for (double scale : {0.8, 1.0, 1.3, 1.6}) {
            const QSize window = windowSize(scale);
            for (const QString &position : {QStringLiteral("top"), QStringLiteral("bottom")}) {
                const QPoint topLeft = dockWindowTopLeft(position, workArea, scale);
                QVERIFY2(QRect(topLeft, window).right() <= workArea.x() + workArea.width(), qPrintable(position));
                QVERIFY2(QRect(topLeft, window).bottom() <= workArea.y() + workArea.height(), qPrintable(position));
                QVERIFY2(topLeft.y() >= workArea.y(), qPrintable(position));
                const QPointF center = orbCenterForTopLeft(topLeft, scale);
                QVERIFY(qAbs(center.x() - (workArea.x() + workArea.width() / 2.0)) <= 1.0);
                const double anchor = position == QLatin1String("top") ? workArea.y() + 40.0
                                                                      : workArea.y() + workArea.height() - 24.0;
                QVERIFY(qAbs(center.y() - anchor) <= 0.5);
                QCOMPARE(windowTopLeftForCenter(center, scale), topLeft);
            }
        }
        QCOMPARE(dockWindowTopLeft(QStringLiteral("top"), QRect(), 1.3), QPoint(0, 0));
    }

    void dragClampKeepsWindowInWorkArea() {
        const QRect workArea(100, 50, 1600, 900);
        const double scale = 1.3;
        const QSize window = windowSize(scale);
        const QPointF low = clampOrbCenter(QPointF(-9000, -9000), workArea, scale);
        const QRect lowRect(windowTopLeftForCenter(low, scale), window);
        QVERIFY(lowRect.left() >= workArea.x());
        QVERIFY(lowRect.top() >= workArea.y());
        const QPointF high = clampOrbCenter(QPointF(9000, 9000), workArea, scale);
        const QRect highRect(windowTopLeftForCenter(high, scale), window);
        QVERIFY(highRect.right() <= workArea.x() + workArea.width());
        QVERIFY(highRect.bottom() <= workArea.y() + workArea.height());
        const QPointF mid(900, 500);
        QCOMPARE(clampOrbCenter(mid, workArea, scale), mid);
        for (double other : {0.8, 1.0, 1.6}) {
            const QSize size = windowSize(other);
            const QPointF corner = clampOrbCenter(QPointF(900, 500), workArea, other);
            const QRect rect(windowTopLeftForCenter(corner, other), size);
            QVERIFY(rect.left() >= workArea.x() - 1);
            QVERIFY(rect.top() >= workArea.y() - 1);
            QVERIFY(rect.right() <= workArea.x() + workArea.width() + 1);
            QVERIFY(rect.bottom() <= workArea.y() + workArea.height() + 1);
        }
    }

    void savedOriginValidation() {
        QCOMPARE(parseSavedOrigin(QJsonValue(12.4), QJsonValue(-30.6)), std::optional<QPoint>(QPoint(12, -31)));
        QVERIFY(!parseSavedOrigin(QJsonValue(1000001.0), QJsonValue(0.0)).has_value());
        QVERIFY(!parseSavedOrigin(QJsonValue(0.0), QJsonValue(-1000001.0)).has_value());
        QVERIFY(!parseSavedOrigin(QJsonValue(QStringLiteral("12")), QJsonValue(0.0)).has_value());
        QVERIFY(!parseSavedOrigin(QJsonValue(), QJsonValue(0.0)).has_value());
        QCOMPARE(parseSavedOrigin(QJsonValue(1000000.0), QJsonValue(-1000000.0)),
                 std::optional<QPoint>(QPoint(1000000, -1000000)));
    }

    void placementDocksRestoresAndPins() {
        const QRect workArea(0, 0, 1920, 1080);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        QCOMPARE(placement.position(), QStringLiteral("bottom"));
        QCOMPARE(placement.windowSize(), windowSize(1.3));
        QCOMPARE(placement.topLeft(), dockWindowTopLeft(QStringLiteral("bottom"), workArea, 1.3));
        QSignalSpy geometry(&placement, &PillPlacement::geometryChanged);
        QSignalSpy cleared(&placement, &PillPlacement::originCleared);
        QSignalSpy parked(&placement, &PillPlacement::parkedChanged);

        placement.setPosition(QStringLiteral("top"));
        QCOMPARE(placement.position(), QStringLiteral("top"));
        QCOMPARE(placement.topLeft(), dockWindowTopLeft(QStringLiteral("top"), workArea, 1.3));
        QVERIFY(geometry.count() >= 1);
        QCOMPARE(cleared.count(), 0);

        placement.restoreOrigin(500, 300);
        QVERIFY(placement.parked());
        QCOMPARE(parked.count(), 1);
        QVERIFY(qAbs(qRound(placement.orbCenter().x()) - 500) <= 1);
        QVERIFY(qAbs(qRound(placement.orbCenter().y()) - 300) <= 1);

        placement.restoreToDock();
        QVERIFY(!placement.parked());
        QCOMPARE(placement.topLeft(), dockWindowTopLeft(QStringLiteral("top"), workArea, 1.3));
        QCOMPARE(cleared.count(), 1);

        placement.restoreOrigin(500, 300);
        cleared.clear();
        placement.setPosition(QStringLiteral("bottom"));
        QVERIFY(!placement.parked());
        QCOMPARE(cleared.count(), 1);
        QCOMPARE(placement.topLeft(), dockWindowTopLeft(QStringLiteral("bottom"), workArea, 1.3));

        placement.setPosition(QStringLiteral("nonsense"));
        QCOMPARE(placement.position(), QStringLiteral("bottom"));

        placement.setMovable(false);
        placement.restoreOrigin(400, 300);
        QVERIFY(!placement.parked());
        placement.setMovable(true);
        placement.restoreOrigin(400, 300);
        QVERIFY(placement.parked());
        cleared.clear();
        placement.setMovable(false);
        QVERIFY(!placement.parked());
        QCOMPARE(cleared.count(), 1);
        QCOMPARE(placement.topLeft(), dockWindowTopLeft(QStringLiteral("bottom"), workArea, 1.3));
    }

    void placementDragThresholdAndClamp() {
        const QRect workArea(0, 0, 1920, 1080);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        placement.setPosition(QStringLiteral("top"));
        placement.setDoubleClickMs(400);
        QSignalSpy dragging(&placement, &PillPlacement::draggingChanged);
        QSignalSpy saved(&placement, &PillPlacement::originSaved);
        QSignalSpy cleared(&placement, &PillPlacement::originCleared);

        const QPoint startTopLeft = placement.topLeft();
        placement.press(QPoint(960, 8), true);
        placement.move(QPoint(964, 8));
        QVERIFY(!placement.dragging());
        QCOMPARE(placement.topLeft(), startTopLeft);
        QCOMPARE(dragging.count(), 0);
        placement.move(QPoint(965, 8));
        QVERIFY(placement.dragging());
        QCOMPARE(dragging.count(), 1);
        QCOMPARE(placement.topLeft(), startTopLeft + QPoint(5, 0));

        placement.move(QPoint(1065, 108));
        const QPointF expected = clampOrbCenter(orbCenterForTopLeft(startTopLeft, 1.3) + QPointF(105, 100),
                                                workArea, 1.3);
        QCOMPARE(placement.topLeft(), windowTopLeftForCenter(expected, 1.3));
        placement.release(QPoint(1065, 108));
        QVERIFY(!placement.dragging());
        QVERIFY(placement.parked());
        QCOMPARE(saved.count(), 1);
        QCOMPARE(saved.first().at(0).toInt(), qRound(placement.orbCenter().x()));
        QCOMPARE(saved.first().at(1).toInt(), qRound(placement.orbCenter().y()));

        placement.cancelDrag();
        placement.restoreOrigin(400, 300);
        cleared.clear();
        placement.setReduceMotion(true);
        placement.press(QPoint(400, 300), true);
        placement.release(QPoint(400, 300));
        QVERIFY(placement.parked());
        placement.press(QPoint(400, 300), true);
        QVERIFY(!placement.parked());
        QCOMPARE(cleared.count(), 1);
        QCOMPARE(placement.topLeft(), dockWindowTopLeft(QStringLiteral("top"), workArea, 1.3));
        placement.release(QPoint(400, 300));
        QVERIFY(!placement.dragging());

        placement.press(QPoint(960, 8), true);
        placement.move(QPoint(1060, 8));
        const QPoint movedTopLeft = placement.topLeft();
        placement.cancelDrag();
        QVERIFY(!placement.dragging());
        QCOMPARE(placement.topLeft(), dockWindowTopLeft(QStringLiteral("top"), workArea, 1.3));
        QVERIFY(movedTopLeft != placement.topLeft());
        QVERIFY(!placement.parked());

        placement.press(QPoint(960, 8), false);
        placement.move(QPoint(1100, 200));
        QVERIFY(!placement.dragging());
        QCOMPARE(placement.topLeft(), dockWindowTopLeft(QStringLiteral("top"), workArea, 1.3));
    }

    void placementDraggedToEdgesClampsAndRescales() {
        const QRect workArea(0, 0, 800, 600);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        placement.setPosition(QStringLiteral("bottom"));
        placement.restoreOrigin(-500, -500);
        const QPointF lowCentre = placement.orbCenter();
        QVERIFY(windowTopLeftForCenter(lowCentre, 1.3).y() >= 0);
        const QSize window = windowSize(1.3);
        const QPoint lowTopLeft = placement.topLeft();
        QVERIFY(lowTopLeft.x() >= 0);
        QVERIFY(lowTopLeft.y() >= 0);

        placement.setScale(1.6);
        QCOMPARE(placement.scale(), 1.6);
        QCOMPARE(placement.windowSize(), windowSize(1.6));
        QVERIFY(windowSize(1.6) != window);
        const QPointF rescaledCentre = clampOrbCenter(lowCentre, workArea, 1.6);
        QCOMPARE(qRound(placement.orbCenter().x()), qRound(rescaledCentre.x()));
        QCOMPARE(qRound(placement.orbCenter().y()), qRound(rescaledCentre.y()));
        const QRect rescaled(placement.topLeft(), placement.windowSize());
        QVERIFY(rescaled.left() >= 0);
        QVERIFY(rescaled.top() >= 0);
        QVERIFY(rescaled.right() <= 800);
        QVERIFY(rescaled.bottom() <= 600);

        placement.setWorkArea(QRect(0, 0, 400, 300));
        const QRect narrowed(placement.topLeft(), placement.windowSize());
        QVERIFY(narrowed.right() <= 400);
        QVERIFY(narrowed.bottom() <= 300);
        QVERIFY(placement.parked());

        placement.restoreToDock();
        QVERIFY(!placement.parked());
        QCOMPARE(placement.topLeft(), dockWindowTopLeft(QStringLiteral("bottom"), QRect(0, 0, 400, 300), 1.6));
    }

    void pillOrbLooksFollowSettings() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillOrb.qml"))), qPrintable(qml.warnings.join('\n')));
        QQuickItem *orb = qml.root();
        QVERIFY(orb);
        QCOMPARE(orb->property("uiScale").toDouble(), 1.3);
        QCOMPARE(orb->property("restWidth").toDouble(), 39.0 * 1.3);
        QCOMPARE(orb->property("takeWidth").toDouble(), 57.0 * 1.3);
        QCOMPARE(orb->implicitWidth(), qRound(widestBody(1.3)) + 16);
        QCOMPARE(orb->implicitHeight(), qRound(18.0 * 1.3) + 16);
        QCOMPARE(orb->property("waveSlotMs").toDouble(), 150.0);
        QCOMPARE(orb->property("waveColor").value<QColor>(), QColor("#FFF5DD"));

        orb->setProperty("pillScale", 2.0);
        QCOMPARE(orb->property("uiScale").toDouble(), 1.6);
        orb->setProperty("pillScale", 0.5);
        QCOMPARE(orb->property("uiScale").toDouble(), 0.8);
        orb->setProperty("pillScale", 1.3);

        orb->setProperty("waveSpeed", 48);
        QCOMPARE(orb->property("waveSlotMs").toDouble(), 75.0);
        orb->setProperty("waveSpeed", 8);
        QCOMPARE(orb->property("waveSlotMs").toDouble(), 450.0);
        orb->setProperty("waveSpeed", 2);
        QCOMPARE(orb->property("waveSlotMs").toDouble(), 450.0);

        orb->setProperty("accent", "tomato");
        QCOMPARE(orb->property("waveColor").value<QColor>(), QColor("#FC5130"));
        orb->setProperty("accent", "amber");
        QCOMPARE(orb->property("waveColor").value<QColor>(), QColor("#F6B23E"));
        orb->setProperty("accent", "paper");
        orb->setProperty("talking", true);
        orb->setProperty("live", false);
        QCOMPARE(orb->property("waveColor").value<QColor>(), QColor("#5E92FF"));
        orb->setProperty("live", true);
        QCOMPARE(orb->property("waveColor").value<QColor>(), QColor("#FFF5DD"));
        orb->setProperty("accent", "amber");
        QCOMPARE(orb->property("waveColor").value<QColor>(), QColor("#F6B23E"));
        orb->setProperty("accent", "paper");

        QVariant height;
        QVERIFY(QMetaObject::invokeMethod(orb, "accentColorFor", Q_RETURN_ARG(QVariant, height),
                                          Q_ARG(QVariant, QStringLiteral("pistachio"))));
        QCOMPARE(height.toString(), QStringLiteral("#BBD987"));

        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void thePillDrawsItsDotsAsCircles() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import QtQuick.Window\n"
                          "Window { width: 100; height: 100; color: 'white'\n"
                          "  PillOrb { id: orb; visible: false }\n"
                          "  Canvas { anchors.fill: parent\n"
                          "    onPaint: { const ctx = getContext('2d'); ctx.fillStyle = 'black';\n"
                          "      orb.capsulePath(ctx, 50, 50, 100, 100); ctx.fill(); } } }",
                          QUrl(QStringLiteral("qrc:/pill/Probe.qml")));
        QScopedPointer<QObject> root(component.create());
        auto *window = qobject_cast<QQuickWindow *>(root.data());
        QVERIFY2(window, qPrintable(component.errorString()));
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_COMPARE(window->grabWindow().pixelColor(50, 50), QColor(Qt::black));
        QCOMPARE(window->grabWindow().pixelColor(13, 13), QColor(Qt::white));
        QCOMPARE(window->grabWindow().pixelColor(17, 17), QColor(Qt::black));
    }

    void pillOrbPaintsRestAndTalking() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        theme.setAppearance(QStringLiteral("dark"));
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillOrb.qml"))), qPrintable(qml.warnings.join('\n')));
        QQuickItem *orb = qml.root();
        QVERIFY(orb);
        orb->setProperty("reduceMotion", true);
        orb->setProperty("talking", false);

        QImage rest = grab(qml.view, QColor("#FFFFFF"));
        QVERIFY(!rest.isNull());
        const QSize restSize(orb->width(), orb->height());
        QVERIFY(restSize.width() >= 80);
        const QPoint center = QPoint(restSize.width() / 2, restSize.height() / 2);
        const QColor fill = rest.pixelColor(center);
        QVERIFY(fill.red() < 80 && fill.green() < 80 && fill.blue() < 80);
        const QColor corner = rest.pixelColor(QPoint(1, 1));
        QVERIFY(corner.red() > 200 && corner.green() > 200 && corner.blue() > 200);

        orb->setProperty("talking", true);
        orb->setProperty("live", true);
        orb->setProperty("micLevel", 1.0);
        orb->setProperty("accent", "tomato");
        orb->setProperty("reduceMotion", false);
        QTest::qWait(350);
        QImage talking = grab(qml.view, QColor("#FFFFFF"));
        QVERIFY(!talking.isNull());
        bool sawWave = false;
        for (int y = talking.height() / 2 - 6; y <= talking.height() / 2 + 6 && !sawWave; ++y) {
            for (int x = talking.width() / 2 - 24; x <= talking.width() / 2 + 24; ++x) {
                const QColor pixel = talking.pixelColor(x, y);
                if (pixel.red() > 150 && pixel.green() < 160 && pixel.blue() < 120) {
                    sawWave = true;
                    break;
                }
            }
        }
        QVERIFY(sawWave);
        QVERIFY(orb->property("animationRunning").toBool());
        orb->setVisible(false);
        QVERIFY(!orb->property("animationRunning").toBool());
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void pillSurfaceMatchesGeometry() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillSurface.qml"))), qPrintable(qml.warnings.join('\n')));
        QQuickItem *surface = qml.root();
        QVERIFY(surface);
        for (double scale : {0.8, 1.0, 1.3, 1.6}) {
            surface->setProperty("pillScale", scale);
            const QSize expected = windowSize(scale);
            QCOMPARE(surface->implicitWidth(), expected.width());
            QCOMPARE(surface->implicitHeight(), expected.height());
        }
        surface->setProperty("pillScale", 1.3);
        surface->setProperty("movable", true);
        surface->setProperty("hovered", true);
        surface->setProperty("handleHovered", true);
        QTest::qWait(180);
        QVERIFY(surface->property("handleReveal").toDouble() > 0.9);
        QVERIFY(surface->property("handleLit").toDouble() > 0.9);
        surface->setProperty("movable", false);
        surface->setProperty("hovered", false);
        QTest::qWait(180);
        QVERIFY(surface->property("handleReveal").toDouble() < 0.1);
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void placementStageSnapsBetweenTopAndBottom() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillPlacementStage.qml"))),
                 qPrintable(qml.warnings.join('\n')));
        QQuickItem *stage = qml.root();
        QVERIFY(stage);
        stage->setProperty("width", 700);
        stage->setProperty("height", 700 * 483 / 1040);
        stage->setProperty("reduceMotion", true);
        stage->setProperty("position", "bottom");
        QTRY_COMPARE(stage->property("orbY").toDouble(), stage->property("bottomRestY").toDouble());
        QSignalSpy positionSpy(stage, SIGNAL(positionChangeRequested(QString)));
        const double bottomY = stage->property("bottomRestY").toDouble();
        QVERIFY(QMetaObject::invokeMethod(stage, "beginDrag", Q_ARG(QVariant, bottomY)));
        QVERIFY(QMetaObject::invokeMethod(stage, "dragTo", Q_ARG(QVariant, bottomY - 1.0)));
        QVERIFY(!stage->property("moved").toBool());
        QVERIFY(QMetaObject::invokeMethod(stage, "dragTo", Q_ARG(QVariant, 120.0)));
        QVERIFY(stage->property("moved").toBool());
        QCOMPARE(stage->property("orbY").toDouble(), 120.0);
        QVERIFY(QMetaObject::invokeMethod(stage, "endDrag", Q_ARG(QVariant, 80.0)));
        QCOMPARE(stage->property("shownPosition").toString(), QStringLiteral("top"));
        QCOMPARE(positionSpy.count(), 1);
        QCOMPARE(positionSpy.first().at(0).toString(), QStringLiteral("top"));
        QCOMPARE(stage->property("orbY").toDouble(), stage->property("topRestY").toDouble());
        QVERIFY(!stage->property("dragging").toBool());

        stage->setProperty("position", "top");
        stage->setProperty("position", "bottom");
        QTRY_COMPARE(stage->property("orbY").toDouble(), stage->property("bottomRestY").toDouble());

        QVERIFY(QMetaObject::invokeMethod(stage, "beginDrag", Q_ARG(QVariant, 200.0)));
        QVERIFY(QMetaObject::invokeMethod(stage, "dragTo", Q_ARG(QVariant, 240.0)));
        QVERIFY(QMetaObject::invokeMethod(stage, "cancelDrag", Q_ARG(QVariant, QVariant())));
        QVERIFY(!stage->property("dragging").toBool());
        QCOMPARE(stage->property("orbY").toDouble(), stage->property("bottomRestY").toDouble());
        QVERIFY(positionSpy.count() == 1);
        QVERIFY(hasText(stage, QStringLiteral("Drag the orb")));
        if (QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(stage)) {
            QCOMPARE(iface->text(QAccessible::Name), QStringLiteral("Orb position"));
            QCOMPARE(iface->text(QAccessible::Description),
                     QStringLiteral("Move to top: Up arrow. Move to bottom: Down arrow."));
        }
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void settingsControlRowsAndCaptions() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillSettings.qml"))),
                 qPrintable(qml.warnings.join('\n')));
        QQuickItem *settings = qml.root();
        QVERIFY(settings);
        settings->setProperty("width", 720);
        settings->setHeight(settings->property("implicitHeight").toReal());
        QVERIFY(qml.item("orbPlacementStage"));
        QVERIFY(qml.item("pillSizeSlider"));
        QVERIFY(qml.item("hairlineSpeedSlider"));
        QVERIFY(qml.item("accentSwatches"));
        QVERIFY(qml.item("showOrbControl"));
        QVERIFY(qml.item("positionBox"));
        QVERIFY(qml.item("pasteVisibilityBoxSwitch"));
        QVERIFY(qml.item("movableSwitch"));
        QVERIFY(qml.item("tooltipsSwitch"));
        QVERIFY(qml.item("soundsSwitch"));

        QQuickItem *sizeSlider = qml.item("pillSizeSlider");
        QCOMPARE(sizeSlider->property("from").toDouble(), 0.8);
        QCOMPARE(sizeSlider->property("to").toDouble(), 1.6);
        QCOMPARE(sizeSlider->property("stepSize").toDouble(), 0.05);
        QQuickItem *speedSlider = qml.item("hairlineSpeedSlider");
        QCOMPARE(speedSlider->property("from").toDouble(), 8.0);
        QCOMPARE(speedSlider->property("to").toDouble(), 48.0);
        QCOMPARE(speedSlider->property("stepSize").toDouble(), 2.0);

        auto captionOf = [&](const QString &row) {
            QQuickItem *rowItem = qml.item(row);
            return rowItem ? findItem(rowItem, QStringLiteral("settingRowCaption"))->property("text").toString()
                           : QString();
        };
        QCOMPARE(captionOf("pillSizeRow"), QStringLiteral("130 % of the app’s pill"));
        QCOMPARE(captionOf("hairlineSpeedRow"),
                 QStringLiteral("24 pt a second. Lines cross the pill in about 1.9 s."));
        QCOMPARE(captionOf("accentRow"), QStringLiteral("Paper. Try a take after picking."));
        QCOMPARE(captionOf("showOrbRow"), QStringLiteral("Rests on screen and wakes when you hover."));

        settings->setProperty("pillVisibility", "auto");
        QCOMPARE(captionOf("showOrbRow"),
                 QStringLiteral("Appears when you start a take and hides when you’re done."));
        settings->setProperty("pillVisibility", "hide");
        QCOMPARE(captionOf("showOrbRow"), QStringLiteral("Hidden. The Kivi key still works everywhere."));
        QCOMPARE(qml.item("orbPlacementStage")->property("hidden").toBool(), true);

        settings->setProperty("pillAccent", "tomato");
        QCOMPARE(captionOf("accentRow"), QStringLiteral("Tomato. Try a take after picking."));
        settings->setProperty("pillAccent", "amber");
        QCOMPARE(captionOf("accentRow"), QStringLiteral("Amber (today). Try a take after picking."));
        settings->setProperty("pillAccent", "paper");

        QQuickItem *resetScale = qml.item("pillSizeResetButton");
        QVERIFY(resetScale);
        QVERIFY(!resetScale->property("enabled").toBool());
        sizeSlider->setProperty("value", 1.5);
        QTRY_COMPARE(captionOf("pillSizeRow"), QStringLiteral("150 % of the app’s pill"));
        QVERIFY(resetScale->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(resetScale, "clicked"));
        QTRY_COMPARE(sizeSlider->property("value").toDouble(), 1.3);
        QTRY_COMPARE(captionOf("pillSizeRow"), QStringLiteral("130 % of the app’s pill"));
        QVERIFY(!resetScale->property("enabled").toBool());

        QVERIFY(hasText(settings, QStringLiteral("Shape & place")));
        QVERIFY(hasText(settings, QStringLiteral("Feedback")));
        QVERIFY(hasText(settings, QStringLiteral("Paste visibility · orb box")));
        QVERIFY(hasText(settings, QStringLiteral("Open the box when Kivi cannot confirm a paste landed.")));
        QCOMPARE(qml.item("pasteVisibilityBoxRow")->property("info").toString(),
                 QStringLiteral("The copy key remains available either way."));
        QCOMPARE(qml.item("pasteVisibilityBoxRow")->property("title").toString(),
                 QStringLiteral("Paste visibility · orb box"));
        QVERIFY(hasText(settings, QStringLiteral("Turn off to pin the orb in place.")));
        QVERIFY(hasText(settings, QStringLiteral("The hint pill under the orb.")));
        QVERIFY(hasText(settings, QStringLiteral("Tones when recording starts, stops, or finishes.")));
        QVERIFY(hasText(settings, QStringLiteral("Pin the pill to the top or bottom center of the active screen")));
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void settingsControlSignalsAndDebounce() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillSettings.qml"))),
                 qPrintable(qml.warnings.join('\n')));
        QQuickItem *settings = qml.root();
        QVERIFY(settings);
        settings->setProperty("width", 720);
        settings->setHeight(settings->property("implicitHeight").toReal());

        QSignalSpy scalePreview(settings, SIGNAL(pillScalePreviewRequested(double)));
        QSignalSpy scaleChange(settings, SIGNAL(pillScaleChangeRequested(double)));
        QQuickItem *sizeSlider = qml.item("pillSizeSlider");
        sizeSlider->setProperty("value", 1.45);
        QCOMPARE(scalePreview.count(), 1);
        QCOMPARE(scalePreview.first().at(0).toDouble(), 1.45);
        QCOMPARE(scaleChange.count(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(scaleChange.count(), 1, 1000);
        QCOMPARE(scaleChange.first().at(0).toDouble(), 1.45);
        QCOMPARE(qml.item("pillSizeRow")->property("width").toReal() > 0, true);
        sizeSlider->setProperty("value", 1.5);
        QTest::qWait(60);
        sizeSlider->setProperty("value", 1.55);
        QTest::qWait(100);
        QCOMPARE(scaleChange.count(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(scaleChange.count(), 2, 1000);
        QCOMPARE(scaleChange.last().at(0).toDouble(), 1.55);

        QSignalSpy speedChange(settings, SIGNAL(pillWaveSpeedChangeRequested(double)));
        QQuickItem *speedSlider = qml.item("hairlineSpeedSlider");
        speedSlider->setProperty("value", 36.0);
        QTRY_COMPARE_WITH_TIMEOUT(speedChange.count(), 1, 1000);
        QCOMPARE(speedChange.first().at(0).toDouble(), 36.0);

        QSignalSpy accent(settings, SIGNAL(pillAccentChangeRequested(QString)));
        QQuickItem *swatches = qml.item("accentSwatches");
        QVERIFY(swatches);
        QVERIFY(QMetaObject::invokeMethod(settings, "selectAccent", Q_ARG(QVariant, QStringLiteral("sky"))));
        QCOMPARE(accent.count(), 1);
        QCOMPARE(accent.first().at(0).toString(), QStringLiteral("sky"));
        QCOMPARE(settings->property("shownAccent").toString(), QStringLiteral("sky"));

        QSignalSpy visibility(settings, SIGNAL(pillVisibilityChangeRequested(QString)));
        QVariant caption;
        QVERIFY(QMetaObject::invokeMethod(settings, "visibilityCaption", Q_RETURN_ARG(QVariant, caption),
                                          Q_ARG(QVariant, QStringLiteral("auto"))));
        QCOMPARE(caption.toString(), QStringLiteral("Appears when you start a take and hides when you’re done."));
        QQuickItem *showControl = qml.item("showOrbControl");
        QVERIFY(showControl);
        QCOMPARE(showControl->property("options").toList().size(), 3);
        QVariantMap options = showControl->property("options").toList().first().toMap();
        QCOMPARE(options.value("value").toString(), QStringLiteral("show"));
        QVERIFY(QMetaObject::invokeMethod(showControl, "activated", Q_ARG(QString, QStringLiteral("auto"))));
        QCOMPARE(visibility.count(), 1);
        QCOMPARE(visibility.first().at(0).toString(), QStringLiteral("auto"));

        qml.view.resize(760, 1800);
        qml.view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&qml.view));
        auto clickSwitch = [&](QQuickItem *control) {
            QVERIFY(control->width() > 0 && control->height() > 0);
            const QPoint pos = control->mapToScene(QPointF(control->width() / 2.0, control->height() / 2.0)).toPoint();
            QTest::mouseClick(&qml.view, Qt::LeftButton, Qt::NoModifier, pos);
        };
        QSignalSpy sounds(settings, SIGNAL(soundsChangeRequested(bool)));
        QSignalSpy preview(settings, SIGNAL(soundsPreviewRequested()));
        QQuickItem *soundsSwitch = qml.item("soundsSwitch");
        clickSwitch(soundsSwitch);
        QTRY_COMPARE(sounds.count(), 1);
        QCOMPARE(sounds.first().at(0).toBool(), false);
        QCOMPARE(preview.count(), 0);
        settings->setProperty("sounds", false);
        QTest::qWait(400);
        clickSwitch(soundsSwitch);
        QTRY_COMPARE(sounds.count(), 2);
        QCOMPARE(sounds.last().at(0).toBool(), true);
        QCOMPARE(preview.count(), 1);
        settings->setProperty("sounds", true);
        QTest::qWait(400);
        clickSwitch(soundsSwitch);
        QTRY_COMPARE(sounds.count(), 3);
        QCOMPARE(sounds.last().at(0).toBool(), false);
        QCOMPARE(preview.count(), 1);

        QSignalSpy movable(settings, SIGNAL(movableChangeRequested(bool)));
        QQuickItem *movableSwitch = qml.item("movableSwitch");
        clickSwitch(movableSwitch);
        QTRY_COMPARE(movable.count(), 1);
        QCOMPARE(movable.first().at(0).toBool(), false);

        QSignalSpy reset(settings, SIGNAL(pillScaleChangeRequested(double)));
        QSignalSpy resetVisibility(settings, SIGNAL(pillVisibilityChangeRequested(QString)));
        QSignalSpy resetSound(settings, SIGNAL(soundsChangeRequested(bool)));
        settings->setProperty("pillScale", 1.5);
        settings->setProperty("pillVisibility", "hide");
        settings->setProperty("sounds", false);
        reset.clear();
        resetVisibility.clear();
        resetSound.clear();
        QVERIFY(QMetaObject::invokeMethod(settings, "resetPane"));
        QCOMPARE(resetVisibility.first().at(0).toString(), QStringLiteral("show"));
        QVERIFY(!resetSound.isEmpty() && resetSound.first().at(0).toBool());
        bool sawScaleReset = false;
        for (const QList<QVariant> &args : reset)
            sawScaleReset = sawScaleReset || qFuzzyCompare(args.at(0).toDouble(), 1.3);
        QVERIFY(sawScaleReset);
        QCOMPARE(settings->property("shownVisibility").toString(), QStringLiteral("show"));
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void settingsButtonBackgroundsFillTheirHeight() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillSettings.qml"))),
                 qPrintable(qml.warnings.join('\n')));
        qml.view.resize(760, 1600);
        qml.view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&qml.view));
        for (const QString &name : {QStringLiteral("accentSwatches"), QStringLiteral("showOrbControl")}) {
            const QList<QQuickItem *> buttons = buttonsUnder(qml.item(name));
            QVERIFY(!buttons.isEmpty());
            for (QQuickItem *button : buttons) {
                QQuickItem *background = button->property("background").value<QQuickItem *>();
                QVERIFY(background);
                QTRY_COMPARE(background->height(), button->height());
            }
        }
    }

    void settingsStageDragRequestsPosition() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillSettings.qml"))),
                 qPrintable(qml.warnings.join('\n')));
        QQuickItem *settings = qml.root();
        QVERIFY(settings);
        qml.view.resize(760, 1600);
        qml.view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&qml.view));
        settings->setProperty("reduceMotion", true);
        QQuickItem *stage = qml.item("orbPlacementStage");
        QVERIFY(stage);
        QTRY_VERIFY(stage->height() > 200);
        QSignalSpy requested(settings, SIGNAL(pillPositionChangeRequested(QString)));
        const double bottomY = stage->property("bottomRestY").toDouble();
        QVERIFY(QMetaObject::invokeMethod(stage, "beginDrag", Q_ARG(QVariant, bottomY)));
        QVERIFY(QMetaObject::invokeMethod(stage, "dragTo", Q_ARG(QVariant, 70.0)));
        QVERIFY(QMetaObject::invokeMethod(stage, "endDrag", Q_ARG(QVariant, 60.0)));
        QCOMPARE(requested.count(), 1);
        QCOMPARE(requested.first().at(0).toString(), QStringLiteral("top"));
        QCOMPARE(settings->property("shownPosition").toString(), QStringLiteral("top"));
        QCOMPARE(qml.item("positionBox")->property("currentIndex").toInt(), 0);
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void dragClearsTheHandlePress() {
        const QRect workArea(0, 0, 1920, 1080);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        placement.setPosition(QStringLiteral("bottom"));
        placement.restoreOrigin(500, 400);
        const QPoint parked = placement.topLeft();
        QSignalSpy cleared(&placement, &PillPlacement::originCleared);

        placement.press(QPoint(500, 400), true);
        placement.move(QPoint(520, 400));
        QVERIFY(placement.dragging());
        placement.release(QPoint(520, 400));
        QVERIFY(placement.parked());
        const QPoint dragged = placement.topLeft();
        QVERIFY(dragged != parked);
        placement.press(QPoint(520, 400), true);
        QVERIFY(placement.parked());
        QCOMPARE(cleared.count(), 0);
        QCOMPARE(placement.topLeft(), dragged);
        placement.release(QPoint(520, 400));

        PillPlacement quiet;
        quiet.setWorkArea(workArea);
        quiet.setPosition(QStringLiteral("bottom"));
        quiet.restoreOrigin(500, 400);
        quiet.setReduceMotion(true);
        quiet.press(QPoint(500, 400), true);
        quiet.move(QPoint(504, 400));
        QVERIFY(!quiet.dragging());
        quiet.release(QPoint(504, 400));
        QVERIFY(quiet.parked());
        quiet.press(QPoint(504, 400), true);
        QVERIFY(!quiet.parked());
        QCOMPARE(quiet.topLeft(), dockWindowTopLeft(QStringLiteral("bottom"), workArea, 1.3));
    }

    void sameDockSideKeepsTheDraggedSpot() {
        const QRect workArea(0, 0, 1920, 1080);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        placement.setPosition(QStringLiteral("bottom"));
        placement.restoreOrigin(500, 400);
        const QPoint parked = placement.topLeft();
        QSignalSpy cleared(&placement, &PillPlacement::originCleared);
        placement.setPosition(QStringLiteral("bottom"));
        placement.setPosition(QStringLiteral("nonsense"));
        QVERIFY(placement.parked());
        QCOMPARE(placement.topLeft(), parked);
        QCOMPARE(placement.position(), QStringLiteral("bottom"));
        QCOMPARE(cleared.count(), 0);

        placement.press(QPoint(500, 400), true);
        placement.move(QPoint(540, 400));
        QVERIFY(placement.dragging());
        const QPoint mid = placement.topLeft();
        placement.setPosition(QStringLiteral("bottom"));
        QVERIFY(placement.dragging());
        QCOMPARE(placement.topLeft(), mid);
        placement.move(QPoint(541, 400));
        QCOMPARE(placement.topLeft().x(), mid.x() + 1);
    }

    void scaleAndWorkAreaKeepADrag() {
        const QRect workArea(0, 0, 1920, 1080);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        placement.setPosition(QStringLiteral("bottom"));
        const QPoint docked = placement.topLeft();
        placement.press(QPoint(960, 1000), true);
        placement.move(QPoint(1100, 700));
        QVERIFY(placement.dragging());
        const QPoint dragged = placement.topLeft();
        QVERIFY(dragged != docked);
        const QPointF center = placement.orbCenter();

        placement.setScale(1.0);
        QVERIFY(placement.dragging());
        const QPointF kept = clampOrbCenter(center, workArea, 1.0);
        QCOMPARE(placement.topLeft(), windowTopLeftForCenter(kept, 1.0));
        QVERIFY(placement.topLeft() != dockWindowTopLeft(QStringLiteral("bottom"), workArea, 1.0));
        const QPoint afterScale = placement.topLeft();
        placement.move(QPoint(1101, 700));
        QCOMPARE(placement.topLeft().x(), afterScale.x() + 1);
        QCOMPARE(placement.topLeft().y(), afterScale.y());

        const QPointF beforeArea = placement.orbCenter();
        const QRect shrunk(0, 0, 400, 300);
        placement.setWorkArea(shrunk);
        QVERIFY(placement.dragging());
        QCOMPARE(placement.topLeft(),
                 windowTopLeftForCenter(clampOrbCenter(beforeArea, shrunk, 1.0), 1.0));
        QVERIFY(placement.topLeft() != dockWindowTopLeft(QStringLiteral("bottom"), shrunk, 1.0));
    }

    void doubleClickGlidesBackToTheDock() {
        const QRect workArea(0, 0, 1920, 1080);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        placement.setPosition(QStringLiteral("bottom"));
        placement.setReduceMotion(false);
        placement.restoreOrigin(400, 300);
        const QPoint from = placement.topLeft();
        const QPoint to = dockWindowTopLeft(QStringLiteral("bottom"), workArea, 1.3);
        QVERIFY(from != to);

        QSignalSpy cleared(&placement, &PillPlacement::originCleared);
        placement.press(QPoint(400, 300), true);
        placement.release(QPoint(400, 300));
        QVERIFY(placement.parked());
        placement.press(QPoint(400, 300), true);
        QVERIFY(!placement.parked());
        QCOMPARE(cleared.count(), 1);
        QCOMPARE(placement.topLeft(), from);
        QTRY_COMPARE(placement.topLeft(), to);

        placement.restoreOrigin(400, 300);
        placement.setReduceMotion(true);
        placement.press(QPoint(400, 300), true);
        placement.release(QPoint(400, 300));
        placement.press(QPoint(400, 300), true);
        QCOMPARE(placement.topLeft(), to);
    }

    void clickDuringTheGlideStillArrives() {
        const QRect workArea(0, 0, 1920, 1080);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        placement.setPosition(QStringLiteral("bottom"));
        placement.restoreOrigin(400, 300);
        const QPoint from = placement.topLeft();
        const QPoint to = dockWindowTopLeft(QStringLiteral("bottom"), workArea, 1.3);
        placement.press(QPoint(400, 300), true);
        placement.release(QPoint(400, 300));
        placement.press(QPoint(400, 300), true);
        QCOMPARE(placement.topLeft(), from);

        placement.press(QPoint(400, 300), true);
        QCOMPARE(placement.topLeft(), from);
        placement.release(QPoint(400, 300));
        QTRY_VERIFY(placement.topLeft() != from);
        QTRY_COMPARE(placement.topLeft(), to);
    }

    void aShortMoveDuringTheGlideStillArrives() {
        const QRect workArea(0, 0, 1920, 1080);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        placement.setPosition(QStringLiteral("bottom"));
        placement.restoreOrigin(400, 300);
        const QPoint from = placement.topLeft();
        const QPoint to = dockWindowTopLeft(QStringLiteral("bottom"), workArea, 1.3);
        placement.press(QPoint(400, 300), true);
        placement.release(QPoint(400, 300));
        placement.press(QPoint(400, 300), true);
        QCOMPARE(placement.topLeft(), from);

        placement.press(QPoint(400, 300), true);
        placement.move(QPoint(404, 300));
        QVERIFY(!placement.dragging());
        placement.release(QPoint(404, 300));
        QTRY_COMPARE(placement.topLeft(), to);
    }

    void aDragDuringTheGlideTakesTheSpot() {
        const QRect workArea(0, 0, 1920, 1080);
        PillPlacement placement;
        placement.setWorkArea(workArea);
        placement.setPosition(QStringLiteral("bottom"));
        placement.restoreOrigin(400, 300);
        const QPoint from = placement.topLeft();
        const QPoint to = dockWindowTopLeft(QStringLiteral("bottom"), workArea, 1.3);
        placement.press(QPoint(400, 300), true);
        placement.release(QPoint(400, 300));
        placement.press(QPoint(400, 300), true);
        QCOMPARE(placement.topLeft(), from);

        placement.press(QPoint(400, 300), true);
        QTRY_VERIFY((placement.topLeft() - from).manhattanLength() > 150);
        const QPoint reached = placement.topLeft();
        placement.move(QPoint(440, 300));
        QVERIFY(placement.dragging());
        const QPoint dragged = placement.topLeft();
        QVERIFY2((dragged - reached).manhattanLength() < 120,
                 qPrintable(QStringLiteral("drag left %1, reached %2").arg(dragged.x()).arg(reached.x())));
        QVERIFY2((dragged - (from + QPoint(40, 0))).manhattanLength() > 80,
                 qPrintable(QStringLiteral("drag jumped to %1 from %2").arg(dragged.x()).arg(from.x())));
        placement.release(QPoint(440, 300));
        QVERIFY(placement.parked());
        QCOMPARE(placement.topLeft(), dragged);
        QVERIFY(dragged != to);
    }

    void windowHoldsTheWidestBody() {
        const double scale = 1.3;
        const double talkingMic = (57.0 + 16.0) * scale;
        QCOMPARE(talkingMic, 94.9);
        const QSize window = windowSize(scale);
        QVERIFY(window.width() >= qRound(talkingMic) + 2 * glowMargin);
        QCOMPARE(bodyCenterInWindow(scale).x(), window.width() / 2.0);
        const double copyHover = (30.0 + 36.0) * scale + 7.0;
        QVERIFY(window.width() >= copyHover);
        const QRect bounds(QPoint(0, 0), window);
        QVERIFY(bounds.contains(bodyHitRect(scale)));
        QVERIFY(bounds.contains(handleHitRect(scale)));
        const QRect workArea(100, 50, 1600, 900);
        const QPointF low = clampOrbCenter(QPointF(-9000, -9000), workArea, scale);
        QVERIFY(QRect(windowTopLeftForCenter(low, scale), window).topLeft().x() >= workArea.x());
        const QPointF high = clampOrbCenter(QPointF(9000, 9000), workArea, scale);
        QVERIFY(QRect(windowTopLeftForCenter(high, scale), window).right()
                <= workArea.x() + workArea.width());
    }

    void speakingSweepAndWarmupAreDrawable() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        theme.setAppearance(QStringLiteral("dark"));
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillOrb.qml"))), qPrintable(qml.warnings.join('\n')));
        QQuickItem *orb = qml.root();
        QVERIFY(orb);
        orb->setProperty("pauseMotion", true);
        orb->setProperty("reduceMotion", true);
        orb->setProperty("accent", QStringLiteral("paper"));
        orb->setProperty("speaking", true);
        QVariantList history;
        for (int i = 0; i < 15; ++i)
            history << 1.0;
        orb->setProperty("waveHistory", history);
        orb->setProperty("waveSlot", 0);
        orb->setProperty("wavePhase", 0);
        orb->setProperty("live", true);

        QImage speaking = grab(qml.view, QColor("#FFFFFF"));
        const int sweep = countWhere(speaking, speaking.rect(), [](QColor pixel) {
            return pixel.blue() > pixel.red() + 25 && pixel.blue() > 120 && pixel.blue() > pixel.green();
        });
        QVERIFY2(sweep > 8, qPrintable(QStringLiteral("sweep pixels %1").arg(sweep)));

        orb->setProperty("speaking", false);
        orb->setProperty("talking", false);
        orb->setProperty("warming", true);
        orb->setProperty("micLevel", 0);
        QImage warming = grab(qml.view, QColor("#FFFFFF"));
        const int gray = countWhere(warming, warming.rect(), [](QColor pixel) {
            return pixel.red() > 120 && pixel.red() < 200 && pixel.green() > 120 && pixel.green() < 200
                   && pixel.blue() > 110 && pixel.blue() < 190 && qAbs(pixel.red() - pixel.green()) < 30
                   && qAbs(pixel.green() - pixel.blue()) < 30;
        });
        const int processing = countWhere(warming, warming.rect(), [](QColor pixel) {
            return pixel.blue() > 180 && pixel.blue() > pixel.red() + 40;
        });
        QVERIFY2(gray > 4, qPrintable(QStringLiteral("warmup pixels %1").arg(gray)));
        QCOMPARE(processing, 0);
        const QPoint middle(warming.width() / 2, warming.height() / 2);
        const QPoint end(middle.x() - qRound(18.0 * 1.3), middle.y());
        QVERIFY2(warming.pixelColor(middle).red() > warming.pixelColor(end).red() + 30,
                 qPrintable(QStringLiteral("middle %1, end %2")
                                .arg(warming.pixelColor(middle).red())
                                .arg(warming.pixelColor(end).red())));
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void copyEndDrawsDividesAndSignals() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        theme.setAppearance(QStringLiteral("dark"));
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillOrb.qml"))), qPrintable(qml.warnings.join('\n')));
        QQuickItem *orb = qml.root();
        QVERIFY(orb);
        orb->setProperty("pauseMotion", true);
        orb->setProperty("reduceMotion", true);
        orb->setProperty("light", false);
        orb->setProperty("copyShown", true);
        QCOMPARE(orb->property("extraWidth").toDouble(), 22.0 * 1.3);
        QCOMPARE(orb->property("copyFocus").toDouble(), 0.0);

        const double extra = 22.0 * 1.3;
        const double bodyW = 39.0 * 1.3 + extra;
        const double iconCx = bodyW / 2.0 - extra + 0.75 + (extra - 0.75) / 2.0;
        const int iconSize = qRound(9.5 * 1.3);
        const QPoint iconCenter(qRound(orb->width() / 2.0 + iconCx), qRound(orb->height() / 2.0));
        const QRect icon(iconCenter.x() - iconSize / 2, iconCenter.y() - iconSize / 2, iconSize, iconSize);
        QImage copiedIdle = grab(qml.view, QColor("#FFFFFF"));
        const int ink = countWhere(copiedIdle, icon, [](QColor pixel) {
            return pixel.red() > 180 && pixel.green() > 180 && pixel.blue() > 190;
        });
        QVERIFY2(ink > 4, qPrintable(QStringLiteral("copy ink pixels %1").arg(ink)));

        orb->setProperty("copied", true);
        QImage checked = grab(qml.view, QColor("#FFFFFF"));
        const int green = countWhere(checked, icon, [](QColor pixel) {
            return pixel.green() > pixel.red() + 15 && pixel.green() > pixel.blue() + 30 && pixel.green() > 140;
        });
        QVERIFY2(green > 4, qPrintable(QStringLiteral("copied ink pixels %1").arg(green)));

        QCOMPARE(orb->property("drawnBodyWidth").toDouble(), 39.0 * 1.3 + 22.0 * 1.3);
        orb->setProperty("hovered", true);
        QCOMPARE(orb->property("extraWidth").toDouble(), 36.0 * 1.3);
        QCOMPARE(orb->property("copyFocus").toDouble(), 1.0);
        QCOMPARE(orb->property("drawnBodyWidth").toDouble(), 30.0 * 1.3 + 36.0 * 1.3);

        QSignalSpy requested(orb, SIGNAL(copyRequested()));
        QQuickItem *segment = qml.item("copySegment");
        QVERIFY(segment);
        QVERIFY(segment->isEnabled());
        const QPoint pos = segment->mapToScene(QPointF(segment->width() / 2.0, segment->height() / 2.0)).toPoint();
        QTest::mouseClick(&qml.view, Qt::LeftButton, Qt::NoModifier, pos);
        QCOMPARE(requested.count(), 1);
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void signEasesAndFades() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        theme.setAppearance(QStringLiteral("dark"));
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillOrb.qml"))), qPrintable(qml.warnings.join('\n')));
        QQuickItem *orb = qml.root();
        QVERIFY(orb);
        orb->setProperty("pauseMotion", true);
        orb->setProperty("reduceMotion", false);
        orb->setProperty("sign", QStringLiteral("mic"));
        QCOMPARE(orb->property("extraWidth").toDouble(), 0.0);
        QVERIFY(QMetaObject::invokeMethod(orb, "stepMotion", Q_ARG(QVariant, 33)));
        const double target = 16.0 * 1.3;
        const double frames = std::min(3.0, 33.0 / 16.0);
        const double factor = 1.0 - std::pow(0.82, frames);
        const double expected = target * factor;
        QCOMPARE(orb->property("extraWidth").toDouble(), expected);
        QVERIFY(orb->property("extraWidth").toDouble() < target - 1.0);
        QCOMPARE(orb->property("signOpacity").toDouble(), expected / target);

        orb->setProperty("reduceMotion", true);
        QCOMPARE(orb->property("extraWidth").toDouble(), target);
        QCOMPARE(orb->property("signOpacity").toDouble(), 1.0);
        QImage full = grab(qml.view, QColor("#101010"));
        const auto orange = [](QColor pixel) {
            return pixel.red() > 160 && pixel.red() > pixel.green() + 40 && pixel.red() > pixel.blue() + 40;
        };
        const int fullInk = countWhere(full, full.rect(), orange);
        QVERIFY2(fullInk > 8, qPrintable(QStringLiteral("sign pixels %1").arg(fullInk)));

        orb->setProperty("reduceMotion", false);
        orb->setProperty("pauseMotion", true);
        orb->setProperty("extraWidth", target * 0.25);
        QCOMPARE(orb->property("signOpacity").toDouble(), 0.25);
        QImage faint = grab(qml.view, QColor("#101010"));
        QVERIFY(countWhere(faint, faint.rect(), orange) < fullInk / 2);
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void processingBarsAndHandleDotsAreDrawn() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        theme.setAppearance(QStringLiteral("dark"));
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillOrb.qml"))), qPrintable(qml.warnings.join('\n')));
        QQuickItem *orb = qml.root();
        QVERIFY(orb);
        orb->setProperty("pauseMotion", true);
        orb->setProperty("reduceMotion", true);
        orb->setProperty("talking", true);
        orb->setProperty("live", false);
        orb->setProperty("lastVoiceHeight", 1.0);
        QImage bars = grab(qml.view, QColor("#FFFFFF"));
        const int blue = countWhere(bars, bars.rect(), [](QColor pixel) {
            return pixel.blue() > 180 && pixel.blue() > pixel.red() + 40 && pixel.red() < 160;
        });
        QVERIFY2(blue > 20, qPrintable(QStringLiteral("processing pixels %1").arg(blue)));

        QmlView surface(theme);
        QVERIFY2(surface.load(QUrl(QStringLiteral("qrc:/pill/PillSurface.qml"))),
                 qPrintable(surface.warnings.join('\n')));
        QQuickItem *pill = surface.root();
        QVERIFY(pill);
        pill->setProperty("reduceMotion", true);
        pill->setProperty("hovered", true);
        pill->setProperty("handleHovered", true);
        QImage handle = grab(surface.view, QColor("#101010"));
        const QRect grip(0, 0, handle.width(), 16);
        const int dots = countWhere(handle, grip, [](QColor pixel) {
            return pixel.red() > 80 && pixel.green() > 80 && pixel.blue() > 70;
        });
        QVERIFY2(dots > 12, qPrintable(QStringLiteral("handle pixels %1").arg(dots)));
        pill->setProperty("hovered", false);
        pill->setProperty("handleHovered", false);
        QImage hidden = grab(surface.view, QColor("#101010"));
        QCOMPARE(countWhere(hidden, grip, [](QColor pixel) {
                     return pixel.red() > 80 && pixel.green() > 80 && pixel.blue() > 70;
                 }),
                 0);
        QVERIFY2(surface.warnings.isEmpty(), qPrintable(surface.warnings.join('\n')));
    }

    void stageDragFollowsTheMouse() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView qml(theme);
        QVERIFY2(qml.load(QUrl(QStringLiteral("qrc:/pill/PillPlacementStage.qml"))),
                 qPrintable(qml.warnings.join('\n')));
        QQuickItem *stage = qml.root();
        QVERIFY(stage);
        qml.view.resize(700, 325);
        qml.view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&qml.view));
        stage->setProperty("reduceMotion", true);
        stage->setProperty("position", QStringLiteral("bottom"));
        QTRY_COMPARE(stage->property("orbY").toDouble(), stage->property("bottomRestY").toDouble());
        QQuickItem *button = qml.item("placementOrb");
        QVERIFY(button);
        const QPoint start = button->mapToScene(QPointF(button->width() / 2.0, button->height() / 2.0)).toPoint();
        QSignalSpy requested(stage, SIGNAL(positionChangeRequested(QString)));
        QTest::mousePress(&qml.view, Qt::LeftButton, Qt::NoModifier, start);
        QVERIFY(stage->property("dragging").toBool());
        const QPoint end(start.x(), 24);
        QTest::mouseMove(&qml.view, end);
        QTest::mouseRelease(&qml.view, Qt::LeftButton, Qt::NoModifier, end);
        QCOMPARE(requested.count(), 1);
        QCOMPARE(requested.first().at(0).toString(), QStringLiteral("top"));
        QVERIFY2(qml.warnings.isEmpty(), qPrintable(qml.warnings.join('\n')));
    }

    void aFocusedPositionListShowsIt() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView settings(theme);
        QVERIFY2(settings.load(QUrl(QStringLiteral("qrc:/pill/PillSettings.qml"))),
                 qPrintable(settings.warnings.join('\n')));
        settings.view.resize(720, qCeil(settings.root()->implicitHeight()));
        QQuickItem *control = settings.item("positionBox");
        QVERIFY(control);
        const QImage opened = grab(settings.view, QColor("#FFFFFF"));
        const QRect around = control->mapRectToScene(control->boundingRect()).toRect();
        settings.view.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&settings.view));
        control->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(settings.view.grabWindow().copy(around) != opened.copy(around));
    }

    void thePositionListAndItsMenuKeepTheirCorners() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView settings(theme);
        QVERIFY2(settings.load(QUrl(QStringLiteral("qrc:/pill/PillSettings.qml"))),
                 qPrintable(settings.warnings.join('\n')));
        QQuickItem *control = settings.item("positionBox");
        QVERIFY(control);
        QQuickItem *face = control->property("background").value<QQuickItem *>();
        QVERIFY(face);
        QCOMPARE(face->property("radius").toDouble(), face->height() / 2.0);
        QObject *popup = control->property("popup").value<QObject *>();
        QVERIFY(popup);
        QObject *menu = popup->property("background").value<QObject *>();
        QVERIFY(menu);
        QCOMPARE(menu->property("radius").toDouble(), 8.0);
        QVERIFY(!grab(settings.view).isNull());
        QVERIFY(popup->setProperty("visible", true));
        QQuickItem *list = popup->property("contentItem").value<QQuickItem *>();
        QVERIFY(list);
        QQuickItem *row = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, 0))
                    && row);
        QQuickItem *fill = row->property("background").value<QQuickItem *>();
        QVERIFY(fill);
        QCOMPARE(fill->property("radius").toDouble(), 8.0);
        QVERIFY2(settings.warnings.isEmpty(), qPrintable(settings.warnings.join('\n')));
    }

    void aFocusedSwitchLightsItsHandle() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        QmlView settings(theme);
        QVERIFY2(settings.load(QUrl(QStringLiteral("qrc:/pill/PillSettings.qml"))),
                 qPrintable(settings.warnings.join('\n')));
        QVERIFY(!grab(settings.view).isNull());
        settings.view.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&settings.view));
        QQuickItem *control = settings.item("tooltipsSwitch");
        QVERIFY(control);
        const auto lit = [control] {
            QQuickItem *track = control->property("indicator").value<QQuickItem *>();
            for (QQuickItem *child : track->childItems()) {
                if (child->property("active").toBool())
                    return true;
            }
            return false;
        };
        QVERIFY(!lit());
        control->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(lit());
    }

    void theDragStageKeepsItsBottomCornersRound() {
        QTemporaryDir dir;
        Theme theme(dir.path() + "/theme", nullptr);
        theme.setAppearance(QStringLiteral("dark"));
        QmlView stage(theme);
        stage.view.resize(400, 300);
        QVERIFY2(stage.load(QUrl(QStringLiteral("qrc:/pill/PillPlacementStage.qml"))),
                 qPrintable(stage.warnings.join('\n')));
        const QImage image = grab(stage.view, QColor("#FF00FF"));
        QVERIFY(!image.isNull());
        QCOMPARE(image.pixelColor(1, image.height() - 2), QColor("#FF00FF"));
        QCOMPARE(image.pixelColor(image.width() - 2, image.height() - 2), QColor("#FF00FF"));
    }

    void windowsCornersIgnoreTheDesktopRadius() {
        QTemporaryDir dir;
        support::RoundedCompositor compositor;
        Theme theme(dir.path(), &compositor);
        QTRY_COMPARE(theme.radius(), 14);

        QmlView settings(theme);
        QVERIFY2(settings.load(QUrl(QStringLiteral("qrc:/pill/PillSettings.qml"))),
                 qPrintable(settings.warnings.join('\n')));
        settings.root()->setProperty("width", 720);
        settings.root()->setHeight(settings.root()->property("implicitHeight").toReal());
        QCOMPARE(settings.item("shapeCard")->property("radius").toDouble(), 10.0);
        QCOMPARE(settings.item("feedbackCard")->property("radius").toDouble(), 10.0);
        QCOMPARE(settings.item("showOrbControl")->property("radius").toDouble(), 9.0);
        QQuickItem *thumb = settings.item("showOrbControl")->childItems().constFirst()->childItems().constFirst();
        QVERIFY(thumb);
        QQuickItem *thumbFill = thumb->property("background").value<QQuickItem *>();
        QVERIFY(thumbFill);
        QCOMPARE(thumbFill->property("radius").toDouble(), 7.0);
        QCOMPARE(settings.item("stagePlate")->property("radius").toDouble(), 16.0);
        QQuickItem *menu = settings.item("positionBox")->property("background").value<QQuickItem *>();
        QVERIFY(menu);
        QCOMPARE(menu->property("radius").toDouble(), menu->height() / 2.0);
        QQuickItem *track = settings.item("pasteVisibilityBoxSwitch")->property("indicator").value<QQuickItem *>();
        QVERIFY(track);
        QCOMPARE(track->property("radius").toDouble(), track->height() / 2.0);
        QQuickItem *reset = settings.item("pillSizeResetButton")->property("background").value<QQuickItem *>();
        QVERIFY(reset);
        QCOMPARE(reset->property("radius").toDouble(), 0.0);
        QQuickItem *swatch = settings.item("accentSwatches")->childItems().constFirst();
        QVERIFY(swatch);
        QQuickItem *dot = swatch->childItems().constFirst()->childItems().constFirst();
        QVERIFY(dot);
        QCOMPARE(dot->property("radius").toDouble(), dot->width() / 2.0);
        for (QQuickItem *owner : {swatch, settings.item("settingRowInfo")}) {
            QObject *tip = owner->findChild<QObject *>(QStringLiteral("hintTip"));
            QVERIFY(tip);
            QCOMPARE(tip->property("background").value<QQuickItem *>()->property("radius").toDouble(), 8.0);
        }
        QVERIFY2(settings.warnings.isEmpty(), qPrintable(settings.warnings.join('\n')));
    }
};

QTEST_MAIN(PillTests)
#include "pill_tests.moc"
