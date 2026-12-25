// Styles v3 apps panel: sections, search, membership actions, chosen-path checks.

#include "desktop/styles_app_choice.h"
#include "ui/theme.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace Kivi;

namespace {

QQuickItem *createItem(QQmlEngine &engine, const QString &url, const QVariantMap &props, const QSize &size) {
    QQmlComponent component(&engine, QUrl(url));
    if (component.isError()) {
        qWarning() << component.errors();
        return nullptr;
    }
    QObject *object = component.beginCreate(engine.rootContext());
    if (!object)
        return nullptr;
    component.completeCreate();
    for (auto it = props.cbegin(); it != props.cend(); ++it)
        object->setProperty(it.key().toUtf8().constData(), it.value());
    auto *item = qobject_cast<QQuickItem *>(object);
    if (!item)
        return nullptr;
    item->setWidth(size.width());
    item->setHeight(size.height());
    return item;
}

QQuickItem *createThemedHost(QQmlEngine &engine, QQuickItem *parent, int width, int height) {
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport QtQuick.Controls.Material\n"
                      "Item { Material.theme: theme.light ? Material.Light : Material.Dark; "
                      "Material.accent: theme.accent }",
                      QUrl());
    auto *host = qobject_cast<QQuickItem *>(component.create(engine.rootContext()));
    host->setParent(parent);
    host->setParentItem(parent);
    host->setSize(QSizeF(width, height));
    return host;
}

QString accessibleText(QQuickItem *item, QAccessible::Text kind) {
    if (!item)
        return {};
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(item);
    return iface ? iface->text(kind) : QString();
}

QQuickItem *findItem(QQuickItem *root, const QString &name) {
    if (!root)
        return nullptr;
    for (QQuickItem *child : root->childItems()) {
        if (child->objectName() == name)
            return child;
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

QList<QQuickItem *> findItems(QQuickItem *root, const QString &name) {
    QList<QQuickItem *> found;
    if (!root)
        return found;
    for (QQuickItem *child : root->childItems()) {
        if (child->objectName() == name)
            found.append(child);
        found += findItems(child, name);
    }
    return found;
}

QString textOf(QQuickItem *item) {
    return item ? item->property("text").toString() : QString();
}

int visibleCount(const QList<QQuickItem *> &items) {
    int count = 0;
    for (QQuickItem *item : items)
        if (item->isVisible())
            ++count;
    return count;
}

QVariantMap app(const QString &bundleId, const QString &name, const QString &caption = {},
                const QString &ownerTitle = {}, bool assigning = false, const QString &error = {}) {
    return QVariantMap{{QStringLiteral("bundleId"), bundleId},
                       {QStringLiteral("name"), name},
                       {QStringLiteral("caption"), caption},
                       {QStringLiteral("ownerTitle"), ownerTitle},
                       {QStringLiteral("assigning"), assigning},
                       {QStringLiteral("error"), error}};
}

QVariantList manyApps(const QString &prefix, int count) {
    QVariantList list;
    for (int i = 0; i < count; ++i)
        list.append(app(prefix + QString::number(i), prefix + QLatin1Char('-') + QString::number(i)));
    return list;
}

void writeFile(const QString &path, const QByteArray &body, bool executable = false) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(body), body.size());
    file.close();
    if (executable) {
        QVERIFY(QFile::setPermissions(path, QFile::permissions(path) | QFileDevice::ExeOwner | QFileDevice::ExeUser));
    }
}

class PanelHarness {
public:
    QTemporaryDir dir;
    Theme theme;
    QQmlEngine engine;
    QQuickItem *panel = nullptr;

    explicit PanelHarness(const QVariantMap &props = {}, const QSize &size = QSize(480, 640))
        : theme(dir.path()) {
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        panel = createItem(engine, QStringLiteral("qrc:/styles/StylesAppsPanel.qml"), props, size);
    }

    ~PanelHarness() {
        if (panel) {
            panel->setParentItem(nullptr);
            delete panel;
        }
    }
};

} // namespace

class StylesAppsPanelTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Material"));
    }

    void choiceAcceptsDesktopNameAndClass() {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("slack.desktop"));
        writeFile(path, "[Desktop Entry]\nType=Application\nName=  Slack  \nExec=slack %u\n"
                        "StartupWMClass=Slack\nIcon=slack\n");
        const StylesAppChoice choice = acceptStylesAppChoice(path);
        QVERIFY(choice.accepted);
        QVERIFY(choice.notice.isEmpty());
        QCOMPARE(choice.identityKey, QStringLiteral("slack"));
        QCOMPARE(choice.displayName, QStringLiteral("Slack"));
        QVERIFY(!choice.identityKey.endsWith(QStringLiteral(".exe")));
    }

    void choiceUsesDesktopIdWhenClassMissing() {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("org.gnome.TextEditor.desktop"));
        writeFile(path, "[Desktop Entry]\nName=Text Editor\nExec=gnome-text-editor\n"
                        "[Desktop Action New]\nName=New note\nStartupWMClass=should-ignore\n");
        const StylesAppChoice choice = acceptStylesAppChoice(path);
        QVERIFY(choice.accepted);
        QCOMPARE(choice.identityKey, QStringLiteral("org.gnome.texteditor"));
        QCOMPARE(choice.displayName, QStringLiteral("Text Editor"));
        QVERIFY(choice.identityKey != QStringLiteral("should-ignore"));
        QVERIFY(!choice.identityKey.endsWith(QStringLiteral(".exe")));
    }

    void choiceDisplayNameFallsBackToFileName() {
        QTemporaryDir dir;
        const QString missingName = dir.filePath(QStringLiteral("code.desktop"));
        writeFile(missingName, "[Desktop Entry]\nExec=code\n");
        const StylesAppChoice fromFile = acceptStylesAppChoice(missingName);
        QVERIFY(fromFile.accepted);
        QCOMPARE(fromFile.identityKey, QStringLiteral("code"));
        QCOMPARE(fromFile.displayName, QStringLiteral("Code"));

        const QString localized = dir.filePath(QStringLiteral("notes.desktop"));
        writeFile(localized, "[Desktop Entry]\nName[en_US]=Only Localized\nExec=notes\n");
        const StylesAppChoice fromLocale = acceptStylesAppChoice(localized);
        QVERIFY(fromLocale.accepted);
        QCOMPARE(fromLocale.displayName, QStringLiteral("Only Localized"));

        const QString both = dir.filePath(QStringLiteral("both.desktop"));
        writeFile(both, "[Desktop Entry]\nName[en]=English Name\nName=Real Name\nStartupWMClass=both\n");
        const StylesAppChoice preferred = acceptStylesAppChoice(both);
        QVERIFY(preferred.accepted);
        QCOMPARE(preferred.displayName, QStringLiteral("Real Name"));
        QCOMPARE(preferred.identityKey, QStringLiteral("both"));

        const QString escaped = dir.filePath(QStringLiteral("visual.desktop"));
        writeFile(escaped, "[Desktop Entry]\nName=Visual\\sStudio\nStartupWMClass=visual\n");
        const StylesAppChoice unescaped = acceptStylesAppChoice(escaped);
        QVERIFY(unescaped.accepted);
        QCOMPARE(unescaped.displayName, QStringLiteral("Visual Studio"));
    }

    void choiceAcceptsExecutableNotWindowsExe() {
        QTemporaryDir dir;
        const QString binary = dir.filePath(QStringLiteral("google-chrome"));
        writeFile(binary, "#!/bin/sh\n", true);
        const StylesAppChoice choice = acceptStylesAppChoice(binary);
        QVERIFY(choice.accepted);
        QCOMPARE(choice.identityKey, QStringLiteral("google-chrome"));
        QCOMPARE(choice.displayName, QStringLiteral("Google-chrome"));
        QVERIFY(!choice.identityKey.endsWith(QStringLiteral(".exe")));

        const QString plain = dir.filePath(QStringLiteral("readme.txt"));
        writeFile(plain, "not an app\n");
        const StylesAppChoice rejected = acceptStylesAppChoice(plain);
        QVERIFY(!rejected.accepted);
        QCOMPARE(rejected.notice, QStringLiteral("We couldn't add Readme.txt."));
        QVERIFY(rejected.identityKey.isEmpty());
    }

    void choiceRejectsLnkExeKiviAndMissing() {
        QTemporaryDir dir;
        const QString link = dir.filePath(QStringLiteral("Slack.lnk"));
        writeFile(link, "shortcut");
        const StylesAppChoice lnk = acceptStylesAppChoice(link);
        QVERIFY(!lnk.accepted);
        QCOMPARE(lnk.notice, QStringLiteral("We couldn't add Slack."));

        const QString exe = dir.filePath(QStringLiteral("slack.exe"));
        writeFile(exe, "MZ", true);
        const StylesAppChoice windowsExe = acceptStylesAppChoice(exe);
        QVERIFY(!windowsExe.accepted);
        QCOMPARE(windowsExe.notice, QStringLiteral("We couldn't add Slack."));
        QVERIFY(windowsExe.identityKey.isEmpty());

        const StylesAppChoice missing = acceptStylesAppChoice(dir.filePath(QStringLiteral("gone.desktop")));
        QVERIFY(!missing.accepted);
        QCOMPARE(missing.notice, QStringLiteral("We couldn't add Gone."));

        const StylesAppChoice empty = acceptStylesAppChoice(QStringLiteral("  "));
        QVERIFY(!empty.accepted);
        QCOMPARE(empty.notice, QStringLiteral("We couldn't add this app."));

        QVERIFY(!acceptStylesAppChoice(dir.path()).accepted);
    }

    void choiceRejectsKiviIdentities() {
        QTemporaryDir dir;
        const QString desktop = dir.filePath(QStringLiteral("kivi.desktop"));
        writeFile(desktop, "[Desktop Entry]\nName=Kivi\nStartupWMClass=kivi\nExec=kivi\n");
        const StylesAppChoice ownDesktop = acceptStylesAppChoice(desktop);
        QVERIFY(!ownDesktop.accepted);
        QCOMPARE(ownDesktop.notice, QStringLiteral("We couldn't add Kivi."));

        const QString sarvam = dir.filePath(QStringLiteral("ai.sarvam.kivi.desktop"));
        writeFile(sarvam, "[Desktop Entry]\nName=Kivi\nStartupWMClass=ai.sarvam.kivi\n");
        QVERIFY(!acceptStylesAppChoice(sarvam).accepted);
        QCOMPARE(acceptStylesAppChoice(sarvam).notice, QStringLiteral("We couldn't add Ai.sarvam.kivi."));

        const QString disguised = dir.filePath(QStringLiteral("notes.desktop"));
        writeFile(disguised, "[Desktop Entry]\nName=Notes\nStartupWMClass=notes\nExec=/usr/bin/kivi %u\n");
        const StylesAppChoice execKivi = acceptStylesAppChoice(disguised);
        QVERIFY(!execKivi.accepted);
        QCOMPARE(execKivi.notice, QStringLiteral("We couldn't add Notes."));

        const QString binary = dir.filePath(QStringLiteral("kivi"));
        writeFile(binary, "#!/bin/sh\n", true);
        QVERIFY(!acceptStylesAppChoice(binary).accepted);
        QCOMPARE(acceptStylesAppChoice(binary).notice, QStringLiteral("We couldn't add Kivi."));

        const QString alias = dir.filePath(QStringLiteral("voice-tool"));
        QVERIFY(QFile::link(binary, alias));
        const StylesAppChoice linked = acceptStylesAppChoice(alias);
        QVERIFY(!linked.accepted);
        QCOMPARE(linked.notice, QStringLiteral("We couldn't add Voice-tool."));

        const QString other = dir.filePath(QStringLiteral("KIVI.EXE"));
        writeFile(other, "MZ");
        QVERIFY(!acceptStylesAppChoice(other).accepted);
    }

    void linuxKeysAreNotWindowsExeLeaves() {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("com.slack.desktop"));
        writeFile(path, "[Desktop Entry]\nName=Slack\nStartupWMClass=slack\nExec=slack\n");
        const StylesAppChoice choice = acceptStylesAppChoice(path);
        QVERIFY(choice.accepted);
        QCOMPARE(choice.identityKey, QStringLiteral("slack"));
        QVERIFY(choice.identityKey != QStringLiteral("slack.exe"));
        QVERIFY(choice.identityKey != QStringLiteral("com.slack"));
    }

    void panelSectionsCountsSearchAndEmpty() {
        PanelHarness harness({{QStringLiteral("voiceTitle"), QStringLiteral("Work")},
                               {QStringLiteral("assignedApps"),
                                QVariantList{app(QStringLiteral("slack"), QStringLiteral("Slack"),
                                                 QStringLiteral("Has its own tone")),
                                             app(QStringLiteral("chrome"), QStringLiteral("Chrome"))}},
                               {QStringLiteral("availableApps"),
                                QVariantList{app(QStringLiteral("firefox"), QStringLiteral("Firefox"), {},
                                                 QStringLiteral("Personal")),
                                             app(QStringLiteral("terminal"), QStringLiteral("Terminal"))}}});
        QVERIFY(harness.panel);
        QCOMPARE(harness.panel->property("inVoiceCount").toInt(), 2);
        QCOMPARE(harness.panel->property("onPcCount").toInt(), 2);
        auto *inTitle = findItem(harness.panel, QStringLiteral("stylesAppsInVoiceTitle"));
        auto *inCount = findItem(harness.panel, QStringLiteral("stylesAppsInVoiceCount"));
        auto *pcTitle = findItem(harness.panel, QStringLiteral("stylesAppsOnPcTitle"));
        auto *pcCount = findItem(harness.panel, QStringLiteral("stylesAppsOnPcCount"));
        QVERIFY(inTitle && inCount && pcTitle && pcCount);
        QCOMPARE(textOf(inTitle), QStringLiteral("In Work"));
        QCOMPARE(textOf(inCount), QStringLiteral("2"));
        QCOMPARE(textOf(pcTitle), QStringLiteral("On this PC"));
        QCOMPARE(textOf(pcCount), QStringLiteral("2"));
        QVERIFY(findItem(harness.panel, QStringLiteral("stylesAppsInVoiceHeader"))->isVisible());
        QVERIFY(findItem(harness.panel, QStringLiteral("stylesAppsOnPcHeader"))->isVisible());

        auto *search = findItem(harness.panel, QStringLiteral("stylesAppsSearch"));
        QVERIFY(search);
        search->setProperty("text", QStringLiteral("  FIRE  "));
        QCOMPARE(harness.panel->property("queryTrimmed").toString(), QStringLiteral("FIRE"));
        QCOMPARE(harness.panel->property("inVoiceCount").toInt(), 0);
        QCOMPARE(harness.panel->property("onPcCount").toInt(), 1);
        QCOMPARE(textOf(pcTitle), QStringLiteral("Add from this PC"));
        QVERIFY(!findItem(harness.panel, QStringLiteral("stylesAppsInVoiceHeader"))->isVisible());
        QCOMPARE(visibleCount(findItems(harness.panel, QStringLiteral("stylesAppPickerRow"))), 1);
        auto *empty = findItem(harness.panel, QStringLiteral("stylesAppsEmpty"));
        QVERIFY(empty);
        QVERIFY(!empty->isVisible());

        search->setProperty("text", QStringLiteral("  zzz  "));
        QCOMPARE(harness.panel->property("inVoiceCount").toInt(), 0);
        QCOMPARE(harness.panel->property("onPcCount").toInt(), 0);
        QVERIFY(empty->isVisible());
        QCOMPARE(textOf(empty), QStringLiteral("No apps match \u201Czzz\u201D."));
        QVERIFY(!findItem(harness.panel, QStringLiteral("stylesAppsOnPcHeader"))->isVisible());

        search->setProperty("text", QString());
        QCOMPARE(harness.panel->property("inVoiceCount").toInt(), 2);
        QCOMPARE(textOf(pcTitle), QStringLiteral("On this PC"));
        QVERIFY(!empty->isVisible());
    }

    void panelActionsRemoveRulesSpinnerAndError() {
        QVariantList assigned{app(QStringLiteral("slack"), QStringLiteral("Slack"),
                                  QStringLiteral("Has its own tone"), {}, false,
                                  QStringLiteral("We couldn't move Slack."))};
        QVariantList available{app(QStringLiteral("firefox"), QStringLiteral("Firefox"), {},
                                   QStringLiteral("Personal")),
                               app(QStringLiteral("terminal"), QStringLiteral("Terminal"), {}, {}, true,
                                   QStringLiteral("We couldn't add Terminal."))};
        PanelHarness harness({{QStringLiteral("voiceTitle"), QStringLiteral("Work")},
                               {QStringLiteral("voiceIsOther"), false},
                               {QStringLiteral("hasGlobal"), true},
                               {QStringLiteral("assignedApps"), assigned},
                               {QStringLiteral("availableApps"), available}},
                              QSize(480, 420));
        QVERIFY(harness.panel);
        QQuickWindow window;
        window.resize(480, 420);
        harness.panel->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(30);

        const QList<QQuickItem *> rows = findItems(harness.panel, QStringLiteral("stylesAppPickerRow"));
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.at(0)->property("action").toString(), QStringLiteral("Remove"));
        QVERIFY(rows.at(0)->property("actionGhost").toBool());
        QCOMPARE(rows.at(1)->property("action").toString(), QStringLiteral("Move here"));
        QCOMPARE(rows.at(1)->property("caption").toString(), QStringLiteral("In Personal"));
        QVERIFY(!rows.at(1)->property("actionGhost").toBool());
        QCOMPARE(rows.at(2)->property("action").toString(), QStringLiteral("Add"));
        QVERIFY(rows.at(2)->property("assigning").toBool());

        auto *remove = findItem(rows.at(0), QStringLiteral("stylesAppPickerAction"));
        QVERIFY(remove && remove->isVisible());
        QCOMPARE(remove->opacity(), 0.0);
        auto *move = findItem(rows.at(1), QStringLiteral("stylesAppPickerAction"));
        QVERIFY(move && move->isVisible());
        QCOMPARE(move->opacity(), 1.0);
        QCOMPARE(textOf(move), QStringLiteral("Move here"));
        auto *add = findItem(rows.at(2), QStringLiteral("stylesAppPickerAction"));
        QVERIFY(add);
        QVERIFY(!add->isVisible());
        auto *spinner = findItem(rows.at(2), QStringLiteral("stylesAppPickerSpinner"));
        QVERIFY(spinner && spinner->isVisible());

        auto *error = findItem(rows.at(0), QStringLiteral("stylesAppPickerError"));
        QVERIFY(error && error->isVisible());
        QCOMPARE(error->x(), 48.0);
        QCOMPARE(textOf(findItem(rows.at(0), QStringLiteral("stylesAppPickerErrorText"))),
                 QStringLiteral("We couldn't move Slack."));
        QCOMPARE(findItem(rows.at(0), QStringLiteral("stylesAppPickerBody"))->height(), 44.0);
        QCOMPARE(findItem(rows.at(1), QStringLiteral("stylesAppPickerBody"))->height(), 44.0);

        QSignalSpy openSpy(harness.panel, SIGNAL(openAppRequested(QString)));
        QSignalSpy assignSpy(harness.panel, SIGNAL(assignRequested(QString,QString,QString)));
        auto *name = findItem(rows.at(0), QStringLiteral("stylesAppPickerName"));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          name->mapToScene(QPointF(8, name->height() / 2)).toPoint());
        QCOMPARE(openSpy.count(), 1);
        QCOMPARE(openSpy.at(0).at(0).toString(), QStringLiteral("slack"));
        QCOMPARE(assignSpy.count(), 0);

        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          move->mapToScene(QPointF(move->width() / 2, move->height() / 2)).toPoint());
        QCOMPARE(assignSpy.count(), 1);
        QCOMPARE(assignSpy.at(0).at(0).toString(), QStringLiteral("firefox"));
        QCOMPARE(assignSpy.at(0).at(1).toString(), QStringLiteral("Firefox"));
        QCOMPARE(assignSpy.at(0).at(2).toString(), QStringLiteral("move"));

        rows.at(0)->forceActiveFocus();
        QTest::keyClick(&window, Qt::Key_Delete);
        QCOMPARE(assignSpy.count(), 2);
        QCOMPARE(assignSpy.at(1).at(2).toString(), QStringLiteral("remove"));
        QTest::keyClick(&window, Qt::Key_Delete, Qt::ShiftModifier);
        QCOMPARE(assignSpy.count(), 2);

        harness.panel->setProperty("voiceIsOther", true);
        QCOMPARE(rows.at(0)->property("action").toString(), QString());
        QVERIFY(!findItem(rows.at(0), QStringLiteral("stylesAppPickerAction"))->isVisible());
        QTest::keyClick(&window, Qt::Key_Delete);
        QCOMPARE(assignSpy.count(), 2);

        harness.panel->setProperty("voiceIsOther", false);
        harness.panel->setProperty("hasGlobal", false);
        QVERIFY(!harness.panel->property("removeAvailable").toBool());
        QCOMPARE(rows.at(0)->property("action").toString(), QString());
        harness.panel->setProperty("hasGlobal", true);
        QVERIFY(harness.panel->property("removeAvailable").toBool());
        QCOMPARE(rows.at(0)->property("action").toString(), QStringLiteral("Remove"));
    }

    void panelChooseBackDoneEscAndFocus() {
        PanelHarness harness({{QStringLiteral("voiceTitle"), QStringLiteral("Work")}});
        QVERIFY(harness.panel);
        QCOMPARE(harness.panel->property("chooseDialogTitle").toString(), QStringLiteral("Add to Work"));
        QCOMPARE(harness.panel->property("chooseDialogNameFilter").toString(), QStringLiteral("Apps (*.desktop)"));
        QVERIFY(!harness.panel->property("chooseDialogNameFilter").toString().contains(QStringLiteral(".exe")));
        QVERIFY(harness.panel->property("chooseDialogAcceptsExecutables").toBool());
        QCOMPARE(harness.panel->property("slideInMs").toInt(), 350);
        QCOMPARE(harness.panel->property("slideOutMs").toInt(), 300);

        QQuickWindow window;
        window.resize(480, 640);
        harness.panel->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(40);
        auto *search = findItem(harness.panel, QStringLiteral("stylesAppsSearch"));
        QVERIFY(search);
        QCOMPARE(window.activeFocusItem(), search);
        QCOMPARE(search->property("placeholderText").toString(), QStringLiteral("Search apps"));
        search->setProperty("text", QStringLiteral("S"));
        QCOMPARE(search->property("placeholderText").toString(), QString());
        QCOMPARE(accessibleText(search, QAccessible::Name), QStringLiteral("Search apps"));

        QSignalSpy backSpy(harness.panel, SIGNAL(backRequested()));
        QSignalSpy doneSpy(harness.panel, SIGNAL(doneRequested()));
        QSignalSpy chooseSpy(harness.panel, SIGNAL(chooseAppRequested()));
        auto *back = findItem(harness.panel, QStringLiteral("stylesAppsBack"));
        auto *done = findItem(harness.panel, QStringLiteral("stylesAppsDone"));
        auto *choose = findItem(harness.panel, QStringLiteral("stylesAppsChoose"));
        QVERIFY(back && done && choose);
        QCOMPARE(textOf(findItem(harness.panel, QStringLiteral("stylesAppsBackLabel"))), QStringLiteral("Work"));
        QCOMPARE(textOf(findItem(harness.panel, QStringLiteral("stylesAppsTitle"))), QStringLiteral("Apps"));
        QCOMPARE(textOf(findItem(harness.panel, QStringLiteral("stylesAppsChooseLabel"))),
                 QStringLiteral("Choose another app\u2026"));
        QCOMPARE(back->property("backTooltipText").toString(), QStringLiteral("Back"));
        QCOMPARE(accessibleText(back, QAccessible::Description), QStringLiteral("esc"));

        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          back->mapToScene(QPointF(back->width() / 2, back->height() / 2)).toPoint());
        QCOMPARE(backSpy.count(), 1);
        QCOMPARE(doneSpy.count(), 0);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          done->mapToScene(QPointF(done->width() / 2, done->height() / 2)).toPoint());
        QCOMPARE(doneSpy.count(), 1);
        QCOMPARE(backSpy.count(), 1);

        search->forceActiveFocus();
        QTest::keyClick(&window, Qt::Key_Escape);
        QCOMPARE(backSpy.count(), 2);
        QCOMPARE(doneSpy.count(), 1);

        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          choose->mapToScene(QPointF(24, choose->height() / 2)).toPoint());
        QCOMPARE(chooseSpy.count(), 1);
        harness.panel->setProperty("choosing", true);
        QVERIFY(!choose->isEnabled());
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          choose->mapToScene(QPointF(24, choose->height() / 2)).toPoint());
        QCOMPARE(chooseSpy.count(), 1);

        QMetaObject::invokeMethod(harness.panel, "slideIn");
        QCOMPARE(harness.panel->property("slideOffset").toDouble(), 460.0);
        QMetaObject::invokeMethod(harness.panel, "settle");
        QCOMPARE(harness.panel->property("slideOffset").toDouble(), 0.0);

        QSignalSpy cleared(harness.panel, SIGNAL(membershipErrorsCleared()));
        QMetaObject::invokeMethod(harness.panel, "unload");
        QCOMPARE(cleared.count(), 1);
        QMetaObject::invokeMethod(harness.panel, "unload");
        QCOMPARE(cleared.count(), 1);
    }

    void panelBuildsFirst24Then6() {
        PanelHarness harness({{QStringLiteral("voiceTitle"), QStringLiteral("Work")},
                               {QStringLiteral("autoFill"), false},
                               {QStringLiteral("assignedApps"), manyApps(QStringLiteral("in"), 10)},
                               {QStringLiteral("availableApps"), manyApps(QStringLiteral("pc"), 30)}},
                              QSize(480, 320));
        QVERIFY(harness.panel);
        QCOMPARE(harness.panel->property("firstRows").toInt(), 24);
        QCOMPARE(harness.panel->property("fillRows").toInt(), 6);
        QCOMPARE(harness.panel->property("builtCount").toInt(), 24);
        QCOMPARE(findItems(harness.panel, QStringLiteral("stylesAppPickerRow")).size(), 24);
        QCOMPARE(harness.panel->property("inVoiceCount").toInt(), 10);
        QCOMPARE(harness.panel->property("onPcCount").toInt(), 30);
        QVERIFY(!harness.panel->property("filling").toBool());

        harness.panel->setProperty("autoFill", true);
        QCOMPARE(harness.panel->property("filling").toBool(), true);
        harness.panel->setProperty("autoFill", false);

        QMetaObject::invokeMethod(harness.panel, "fillBatch");
        QCOMPARE(harness.panel->property("builtCount").toInt(), 30);
        QCOMPARE(findItems(harness.panel, QStringLiteral("stylesAppPickerRow")).size(), 30);

        auto *search = findItem(harness.panel, QStringLiteral("stylesAppsSearch"));
        search->setProperty("text", QStringLiteral("pc-29"));
        QCOMPARE(harness.panel->property("builtCount").toInt(), 30);
        QCOMPARE(harness.panel->property("onPcCount").toInt(), 1);
        QCOMPARE(harness.panel->property("inVoiceCount").toInt(), 0);
        QVERIFY(!findItem(harness.panel, QStringLiteral("stylesAppsEmpty"))->isVisible());
        QCOMPARE(visibleCount(findItems(harness.panel, QStringLiteral("stylesAppPickerRow"))), 0);

        for (int i = 0; i < 8 && harness.panel->property("builtCount").toInt() < 40; ++i)
            QMetaObject::invokeMethod(harness.panel, "fillBatch");
        QCOMPARE(harness.panel->property("builtCount").toInt(), 40);
        QCOMPARE(visibleCount(findItems(harness.panel, QStringLiteral("stylesAppPickerRow"))), 1);

        search->setProperty("text", QString());
        harness.panel->setProperty("assignedApps", manyApps(QStringLiteral("again"), 4));
        search->setProperty("text", QStringLiteral("again"));
        harness.panel->setProperty("availableApps", manyApps(QStringLiteral("more"), 12));
        QCOMPARE(harness.panel->property("builtCount").toInt(), 16);
        QCOMPARE(findItems(harness.panel, QStringLiteral("stylesAppPickerRow")).size(), 16);
    }

    void accessibleNamesMatchWindows() {
        PanelHarness harness({{QStringLiteral("voiceTitle"), QStringLiteral("Work")},
                               {QStringLiteral("assignedApps"),
                                QVariantList{app(QStringLiteral("slack"), QStringLiteral("Slack"),
                                                 QStringLiteral("Has its own tone"))}},
                               {QStringLiteral("availableApps"),
                                QVariantList{app(QStringLiteral("terminal"), QStringLiteral("Terminal"))}}});
        QVERIFY(harness.panel);
        QCOMPARE(accessibleText(harness.panel, QAccessible::Name), QStringLiteral("Apps"));
        QCOMPARE(accessibleText(findItem(harness.panel, QStringLiteral("stylesAppsBack")), QAccessible::Name),
                 QStringLiteral("Back to Work"));
        QCOMPARE(accessibleText(findItem(harness.panel, QStringLiteral("stylesAppsSearch")), QAccessible::Name),
                 QStringLiteral("Search apps"));
        QCOMPARE(accessibleText(findItem(harness.panel, QStringLiteral("stylesAppsDone")), QAccessible::Name),
                 QStringLiteral("Done"));
        QCOMPARE(accessibleText(findItem(harness.panel, QStringLiteral("stylesAppsChoose")), QAccessible::Name),
                 QStringLiteral("Choose another app\u2026"));

        const QList<QQuickItem *> rows = findItems(harness.panel, QStringLiteral("stylesAppPickerRow"));
        QCOMPARE(rows.size(), 2);
        QCOMPARE(accessibleText(rows.at(0), QAccessible::Name), QStringLiteral("Slack, Has its own tone"));
        QCOMPARE(accessibleText(rows.at(0), QAccessible::Description),
                 QStringLiteral("Press Delete to remove Slack"));
        QCOMPARE(accessibleText(findItem(rows.at(0), QStringLiteral("stylesAppPickerAction")), QAccessible::Name),
                 QStringLiteral("Remove Slack"));
        QCOMPARE(accessibleText(rows.at(1), QAccessible::Name), QStringLiteral("Terminal"));
        QCOMPARE(accessibleText(rows.at(1), QAccessible::Description), QString());
        QCOMPARE(accessibleText(findItem(rows.at(1), QStringLiteral("stylesAppPickerAction")), QAccessible::Name),
                 QStringLiteral("Add Terminal"));
    }

    void rowGhostOpacityAndDelete() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *row = createItem(engine, QStringLiteral("qrc:/styles/StylesAppPickerRow.qml"),
                                     {{QStringLiteral("bundleId"), QStringLiteral("slack")},
                                      {QStringLiteral("name"), QStringLiteral("Slack")},
                                      {QStringLiteral("action"), QStringLiteral("Remove")},
                                      {QStringLiteral("actionGhost"), true}},
                                     QSize(480, 38));
        QVERIFY(row);
        QVariant opacity;
        QMetaObject::invokeMethod(row, "actionOpacity", Q_RETURN_ARG(QVariant, opacity), Q_ARG(QVariant, false),
                                  Q_ARG(QVariant, false));
        QCOMPARE(opacity.toDouble(), 0.0);
        QMetaObject::invokeMethod(row, "actionOpacity", Q_RETURN_ARG(QVariant, opacity), Q_ARG(QVariant, true),
                                  Q_ARG(QVariant, false));
        QCOMPARE(opacity.toDouble(), 1.0);
        QMetaObject::invokeMethod(row, "actionOpacity", Q_RETURN_ARG(QVariant, opacity), Q_ARG(QVariant, false),
                                  Q_ARG(QVariant, true));
        QCOMPARE(opacity.toDouble(), 1.0);
        QCOMPARE(row->property("bodyHeight").toInt(), 38);
        row->setProperty("caption", QStringLiteral("Has its own tone"));
        QCOMPARE(row->property("bodyHeight").toInt(), 44);
        QCOMPARE(row->property("deleteHelp").toString(), QStringLiteral("Press Delete to remove Slack"));

        auto *action = findItem(row, QStringLiteral("stylesAppPickerAction"));
        QVERIFY(action);
        QCOMPARE(action->opacity(), 0.0);
        QQuickWindow window;
        window.resize(480, 80);
        row->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(20);
        row->forceActiveFocus();
        QCOMPARE(action->opacity(), 1.0);

        QSignalSpy actionSpy(row, SIGNAL(actionTriggered()));
        QSignalSpy activatedSpy(row, SIGNAL(activated()));
        QTest::keyClick(&window, Qt::Key_Delete);
        QCOMPARE(actionSpy.count(), 1);
        QCOMPARE(activatedSpy.count(), 0);
        QTest::keyClick(&window, Qt::Key_Delete, Qt::ControlModifier);
        QCOMPARE(actionSpy.count(), 1);

        row->setParentItem(nullptr);
        delete row;
    }

    void screenshotsRenderWhenRequested() {
        const QString dir = qEnvironmentVariable("KIVI_RENDER_DIR");
        if (dir.isEmpty())
            QSKIP("KIVI_RENDER_DIR not set");
        QDir().mkpath(dir + QStringLiteral("/styles"));
        for (const QString &mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
            QTemporaryDir themeDir;
            Theme theme(themeDir.path());
            theme.setAppearance(mode);
            QQmlEngine engine;
            engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
            const QVariantList assigned{
                app(QStringLiteral("slack"), QStringLiteral("Slack"), QStringLiteral("Has its own tone"), {}, false,
                    QStringLiteral("We couldn't move Slack."))};
            const QVariantList available{
                app(QStringLiteral("firefox"), QStringLiteral("Firefox"), {}, QStringLiteral("Personal")),
                app(QStringLiteral("terminal"), QStringLiteral("Terminal"))};
            QQuickItem *panel = createItem(engine, QStringLiteral("qrc:/styles/StylesAppsPanel.qml"),
                                           {{QStringLiteral("voiceTitle"), QStringLiteral("Work")},
                                            {QStringLiteral("assignedApps"), assigned},
                                            {QStringLiteral("availableApps"), available}},
                                           QSize(480, 560));
            QVERIFY(panel);
            QMetaObject::invokeMethod(panel, "settle");
            QQuickWindow window;
            window.resize(480, 560);
            window.setColor(theme.background());
            panel->setParentItem(createThemedHost(engine, window.contentItem(), 480, 560));
            window.show();
            QTest::qWait(160);
            QVERIFY(window.grabWindow().save(QStringLiteral("%1/styles/StylesAppsPanel-%2.png").arg(dir, mode)));

            auto *search = findItem(panel, QStringLiteral("stylesAppsSearch"));
            QVERIFY(search);
            search->setProperty("text", QStringLiteral("fire"));
            QTest::qWait(80);
            QVERIFY(window.grabWindow().save(QStringLiteral("%1/styles/StylesAppsPanel-search-%2.png").arg(dir, mode)));
            search->setProperty("text", QStringLiteral("zzzz"));
            QTest::qWait(40);
            QVERIFY(window.grabWindow().save(QStringLiteral("%1/styles/StylesAppsPanel-empty-%2.png").arg(dir, mode)));

            QQuickItem *row = createItem(engine, QStringLiteral("qrc:/styles/StylesAppPickerRow.qml"),
                                         {{QStringLiteral("name"), QStringLiteral("Firefox")},
                                          {QStringLiteral("caption"), QStringLiteral("In Personal")},
                                          {QStringLiteral("action"), QStringLiteral("Move here")},
                                          {QStringLiteral("error"), QStringLiteral("We couldn't move Firefox.")}},
                                         QSize(480, 88));
            QVERIFY(row);
            QQuickWindow rowWindow;
            rowWindow.resize(480, 88);
            rowWindow.setColor(theme.background());
            row->setParentItem(createThemedHost(engine, rowWindow.contentItem(), 480, 88));
            rowWindow.show();
            QTest::qWait(80);
            QVERIFY(rowWindow.grabWindow().save(QStringLiteral("%1/styles/StylesAppPickerRow-%2.png").arg(dir, mode)));
            row->setParentItem(nullptr);
            delete row;
            panel->setParentItem(nullptr);
            delete panel;
        }
    }
};

QTEST_MAIN(StylesAppsPanelTests)
#include "styles_apps_panel_tests.moc"
