// The answer box as the pill process runs it: its own window, drawn from what the service publishes.

#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QScreen>
#include <QtTest>

#include "core/paths.h"
#include "ipc/client.h"
#include "ipc/server.h"
#include "ui/models/models.h"
#include "ui/theme.h"

#include "support/files.h"

using namespace Qt::StringLiterals;
using namespace support;

namespace {

QJsonObject section(const QString &role, const QString &text, const QString &action = {}) {
    return {{"role", role}, {"text", text}, {"action", action}, {"detail", ""}, {"turnId", "turn-1"}};
}

QJsonObject boxWith(const QJsonArray &sections) {
    return {{"open", true}, {"sections", sections}, {"count", 1}, {"copyText", "Paris."}, {"followUp", true}};
}

struct Sent {
    QString name;
    QJsonObject request;
};

struct Rig {
    ServiceProfile profile;
    kivi::ipc::Server server;
    QList<Sent> sent;
    QJsonObject box{{"open", false}};
    QString position = "bottom";
    kivi::ui::Theme theme{profile.dir.path() + "/theme", nullptr};
    QQmlEngine engine;
    std::unique_ptr<QQmlContext> context;
    std::unique_ptr<kivi::ipc::Client> client;

    bool start(const QString &role = u"pill"_s) {
        KiviPaths::ensureDir(KiviPaths::runtimeDir());
        server.topic(u"state"_s, [this] {
            return QJsonObject{{"state", QJsonObject{{"settings", QJsonObject{{"pillPosition", position}}}}}};
        });
        server.topic(u"hey_kivi"_s, [this] { return box; });
        for (const char *name : {"hey_kivi_answer", "hey_kivi_close", "hey_kivi_copy", "hey_kivi_copy_original",
                                 "hey_kivi_undo", "hey_kivi_follow_up", "hey_kivi_hover"}) {
            server.command(QLatin1String(name), [this, name](const QJsonObject &request, Reply reply) {
                sent.append({QLatin1String(name), request});
                reply(true, {}, {});
            });
        }
        if (!server.listen(KiviPaths::socketPath()))
            return false;
        context = std::make_unique<QQmlContext>(engine.rootContext());
        context->setContextProperty(u"theme"_s, &theme);
        client = std::make_unique<kivi::ipc::Client>(role);
        kivi::ui::addViewModels(*client, *context);
        client->connectToService();
        return QTest::qWaitFor([this] { return client->connected(); }, 4000);
    }

    void publish(const QJsonObject &next) {
        box = next;
        server.publish(u"hey_kivi"_s);
    }

    static QQuickView *window() {
        for (QWindow *window : QGuiApplication::allWindows()) {
            auto *view = qobject_cast<QQuickView *>(window);
            if (view && view->rootObject() && view->rootObject()->objectName() == "answerBox"_L1)
                return view;
        }
        return nullptr;
    }

    static QQuickItem *find(QQuickItem *from, const QString &name) {
        for (auto *child : from->childItems()) {
            if (child->objectName() == name)
                return child;
            if (auto *found = find(child, name))
                return found;
        }
        return nullptr;
    }

    static bool click(const QString &name) {
        const auto target = [name] { return find(window()->rootObject(), name); };
        const auto centre = [target] {
            return target()->mapToScene({target()->width() / 2, target()->height() / 2}).toPoint();
        };
        if (!QTest::qWaitFor([&] {
                return target() && target()->isVisible() && target()->width() > 0
                       && QRect({}, window()->size()).contains(centre());
            }))
            return false;
        QTest::mouseClick(window(), Qt::LeftButton, {}, centre());
        return true;
    }

    int count(const QString &name) const {
        int found = 0;
        for (const Sent &command : sent)
            found += command.name == name;
        return found;
    }
};

bool refusesFocus() {
    return Rig::window()->flags().testFlag(Qt::WindowDoesNotAcceptFocus);
}

} // namespace

class HeyKiviWindowTests : public QObject {
    Q_OBJECT

private slots:
    void theBoxHasAWindowThatLeavesTheFocusAlone() {
        Rig rig;
        QVERIFY(rig.start());
        QVERIFY(Rig::window());
        QVERIFY(!Rig::window()->isVisible());
        rig.publish(boxWith({section("answer", "Paris.")}));
        QTRY_VERIFY(Rig::window()->isVisible());
        QVERIFY(refusesFocus());
        QCOMPARE(Rig::window()->width(), 420);
        rig.publish({{"open", false}});
        QTRY_VERIFY(!Rig::window()->isVisible());
    }

    void theBoxSitsAtThePillsEdge() {
        Rig rig;
        QVERIFY(rig.start());
        rig.publish(boxWith({section("answer", "Paris.")}));
        QTRY_VERIFY(Rig::window()->isVisible());
        const QRect screen = QGuiApplication::primaryScreen()->geometry();
        QTRY_VERIFY(screen.bottom() - Rig::window()->geometry().bottom() < 60);
        QVERIFY(screen.bottom() - Rig::window()->geometry().bottom() > 30);
        rig.position = "top";
        rig.server.publish(u"state"_s);
        QTRY_VERIFY(Rig::window()->y() - screen.y() < 80);
        QVERIFY(Rig::window()->y() - screen.y() > 30);
    }

    void theKeyboardIsTakenOnlyWhileTypingAReply() {
        Rig rig;
        QVERIFY(rig.start());
        rig.publish(boxWith({section("question", "Who is it to?"), section("input", "Reply…", "answer")}));
        QTRY_VERIFY(Rig::window()->isVisible());
        QVERIFY(refusesFocus());
        QVERIFY(Rig::click("answerField"));
        QTRY_VERIFY(!refusesFocus());
        QVERIFY(QTest::qWaitForWindowActive(Rig::window()));
        for (const char letter : QByteArray("Priya"))
            QTest::keyClick(Rig::window(), letter);
        QTest::keyClick(Rig::window(), Qt::Key_Return);
        QTRY_COMPARE(rig.count("hey_kivi_answer"), 1);
        QCOMPARE(rig.sent.constLast().request.value("text").toString(), "Priya");
        QTest::keyClick(Rig::window(), Qt::Key_Escape);
        QTRY_COMPARE(rig.count("hey_kivi_close"), 1);
        QTRY_VERIFY(refusesFocus());
    }

    void sendingAReplyGivesTheKeyboardBack() {
        Rig rig;
        QVERIFY(rig.start());
        rig.publish(boxWith({section("question", "Who is it to?"), section("input", "Reply…", "answer")}));
        QVERIFY(Rig::click("answerField"));
        QTRY_VERIFY(!refusesFocus());
        QVERIFY(QTest::qWaitForWindowActive(Rig::window()));
        QTest::keyClick(Rig::window(), 'P');
        QTest::keyClick(Rig::window(), Qt::Key_Return);
        QVERIFY(refusesFocus());
        QTRY_COMPARE(rig.count("hey_kivi_answer"), 1);
    }

    void whatIsClickedReachesTheService() {
        Rig rig;
        QVERIFY(rig.start());
        rig.publish(boxWith({section("answer", "Paris."), section("button", "Undo", "undo")}));
        QVERIFY(Rig::click("undoButton"));
        QTRY_COMPARE(rig.count("hey_kivi_undo"), 1);
        QVERIFY(Rig::click("copyButton"));
        QTRY_COMPARE(rig.count("hey_kivi_copy"), 1);
        QVERIFY(Rig::click("followUpButton"));
        QTRY_COMPARE(rig.count("hey_kivi_follow_up"), 1);
        rig.publish(boxWith({section("button", "Copy original", "copyOriginal")}));
        QVERIFY(Rig::click("copyOriginalButton"));
        QTRY_COMPARE(rig.count("hey_kivi_copy_original"), 1);
        QVERIFY(Rig::click("closeButton"));
        QTRY_COMPARE(rig.count("hey_kivi_close"), 1);
        QVERIFY(refusesFocus());
    }

    void aWindowOpensNoSecondBox() {
        Rig rig;
        QVERIFY(rig.start(u"window"_s));
        QVERIFY(!Rig::window());
    }
};

QTEST_MAIN(HeyKiviWindowTests)
#include "heykivi_window_tests.moc"
