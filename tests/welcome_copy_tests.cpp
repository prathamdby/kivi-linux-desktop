// Lesson copy that must match the Windows confirm sentence, and must not
// invent a desktop-settings note when shortcut capture is unavailable.

#include "support/qml.h"

#include <QFile>
#include <QJSValue>
#include <QQmlContext>
#include <QQuickView>
#include <QTemporaryDir>

using kivi::ui::Theme;

namespace {

const QString kEscapeConfirm = QStringLiteral(
    "did you mean to cancel this take? press esc again to confirm. you can turn off esc in settings.");
const QString kSettingsClause = QStringLiteral("you can turn off esc in settings.");
const QString kInventedNote =
    QStringLiteral("To use a different key, change it in your desktop’s keyboard settings.");

void collectText(QQuickItem *item, QStringList *found) {
    if (!item)
        return;
    const QVariant text = item->property("text");
    if (text.canConvert<QString>() && !text.toString().isEmpty())
        found->append(text.toString());
    for (auto *child : item->childItems())
        collectText(child, found);
}

} // namespace

class WelcomeCopyTests : public QObject {
    Q_OBJECT

private:
    QQmlEngine m_engine;

    QVariantMap lessonView(const QVariantMap &state) {
        const QJSValue loaded = m_engine.importModule(QStringLiteral(":/welcome/LessonCopy.mjs"));
        const QJSValue result = loaded.property(QStringLiteral("lessonView")).call({m_engine.toScriptValue(state)});
        if (result.isError())
            qWarning() << result.toString();
        return result.toVariant().toMap();
    }

private slots:
    void escapeConfirmNamesTheSettingsSwitch() {
        const QString subtitle = lessonView({{QStringLiteral("scene"), QStringLiteral("Dictate")},
                                              {QStringLiteral("talk"), QStringLiteral("Right Alt")},
                                              {QStringLiteral("edit"), QStringLiteral("Super + Alt + E")},
                                              {QStringLiteral("escapePending"), true}})
                                     .value(QStringLiteral("subtitle"))
                                     .toString();
        QVERIFY2(subtitle.contains(kSettingsClause), qPrintable(subtitle));
        QCOMPARE(subtitle, kEscapeConfirm);
    }

    void unavailableCaptureDoesNotInventADesktopNote() {
        QFile scene(QStringLiteral(":/welcome/LessonScene.qml"));
        QVERIFY(scene.open(QIODevice::ReadOnly));
        const QString source = QString::fromUtf8(scene.readAll());
        QVERIFY2(!source.contains(kInventedNote), "invented desktop-settings sentence is still in the scene");

        QTemporaryDir themeDir;
        Theme theme(themeDir.path(), nullptr);
        theme.setAppearance(QStringLiteral("light"));
        QQuickView view;
        QStringList warnings;
        view.engine()->rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QObject::connect(view.engine(), &QQmlEngine::warnings, &view, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        view.setInitialProperties({{QStringLiteral("scene"), QStringLiteral("Meet")},
                                   {QStringLiteral("captureAvailable"), false},
                                   {QStringLiteral("reducedMotion"), true}});
        view.resize(1180, 760);
        view.setSource(QUrl(QStringLiteral("qrc:/welcome/LessonScene.qml")));
        view.show();
        QVERIFY(QTest::qWaitForWindowActive(&view));
        auto *root = view.rootObject();
        QVERIFY(root);
        QStringList shown;
        collectText(root, &shown);
        for (const QString &line : shown)
            QVERIFY2(!line.contains(kInventedNote), qPrintable(line));
        QVERIFY(!support::item(root, QStringLiteral("lessonKeyNote")));
        auto *link = support::item(root, QStringLiteral("lessonChangeKey"));
        QVERIFY(link && !link->isVisible());
        QCOMPARE(warnings, QStringList());
    }
};

QTEST_MAIN(WelcomeCopyTests)
#include "welcome_copy_tests.moc"
