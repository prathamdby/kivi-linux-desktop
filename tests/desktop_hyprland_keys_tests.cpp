#include "desktop/input/hyprland.h"

#include "support/files.h"

#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace kivi::desktop;
using namespace Qt::StringLiterals;

namespace {

class RecordingKeys : public KeySender {
public:
    explicit RecordingKeys(QStringList &sent) : m_sent(sent) {}
    bool ready(Message *) override { return true; }
    bool paste(const std::optional<FocusedWindow> &, bool) override { return record(u"paste"_s); }
    bool copy(const FocusedWindow &, bool) override { return record(u"copy"_s); }
    bool pressReturn(const FocusedWindow &) override { return record(u"return"_s); }

private:
    bool record(const QString &what) {
        m_sent.append(what);
        return true;
    }
    QStringList &m_sent;
};

} // namespace

class HyprlandKeysTests : public QObject {
    Q_OBJECT

private slots:
    void init() {
        m_dir = std::make_unique<QTemporaryDir>();
        m_path = qgetenv("PATH");
        qputenv("PATH", m_dir->path().toUtf8() + ":" + m_path);
        m_fallback.clear();
    }

    void cleanup() { qputenv("PATH", m_path); }

    void pasteUsesTheDispatcher() {
        answer("echo ok");
        QVERIFY(keys()->paste(std::nullopt, false));
        QCOMPARE(calls(), QStringList{u"dispatch sendshortcut CTRL,V,activewindow"_s});
        QVERIFY(m_fallback.isEmpty());
    }

    void terminalCopyAndEnterCarryTheirModifiers() {
        answer("echo ok");
        const auto sender = keys();
        QVERIFY(sender->copy(FocusedWindow{}, true));
        QVERIFY(sender->pressReturn(FocusedWindow{}));
        QCOMPARE(calls(), (QStringList{u"dispatch sendshortcut CTRL SHIFT,C,activewindow"_s,
                                       u"dispatch sendshortcut ,Return,activewindow"_s}));
    }

    void luaConfigTakesTheEvalForm() {
        answer("if [ \"$1\" = eval ]; then echo ok; else echo 'unknown request'; fi");
        QVERIFY(keys()->paste(std::nullopt, false));
        QCOMPARE(calls().size(), 2);
        QCOMPARE(calls().last(), u"eval hl.dispatch(hl.dsp.send_shortcut({ mods = \"CTRL\", key = \"V\", "
                                 "window = \"activewindow\" }))"_s);
        QVERIFY(m_fallback.isEmpty());
    }

    void refusalFallsBack() {
        answer("echo 'unknown request'; exit 1");
        QVERIFY(keys()->paste(std::nullopt, false));
        QCOMPARE(m_fallback, QStringList{u"paste"_s});
    }

    void aDispatcherThatHangsIsNotFollowedByASecondPaste() {
        answer("exec sleep 5");
        QVERIFY(!keys()->paste(std::nullopt, false));
        QCOMPARE(calls().size(), 1);
        QVERIFY(m_fallback.isEmpty());
    }

private:
    void answer(const QByteArray &body) {
        QVERIFY(support::writeExecutable(m_dir->filePath(u"hyprctl"_s),
                                         "#!/bin/sh\necho \"$*\" >>'" + m_dir->filePath(u"calls"_s).toUtf8() + "'\n"
                                             + body + "\n"));
    }
    QStringList calls() const {
        QFile file(m_dir->filePath(u"calls"_s));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(file.readAll()).split(u'\n', Qt::SkipEmptyParts);
    }
    std::unique_ptr<KeySender> keys() { return makeHyprlandKeys(std::make_unique<RecordingKeys>(m_fallback)); }

    std::unique_ptr<QTemporaryDir> m_dir;
    QByteArray m_path;
    QStringList m_fallback;
};

QTEST_GUILESS_MAIN(HyprlandKeysTests)
#include "desktop_hyprland_keys_tests.moc"
