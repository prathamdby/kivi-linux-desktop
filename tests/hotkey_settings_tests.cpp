// Chords and the settings that name them.

#include "core/hotkey_chords.h"
#include "store/settings.h"
#include "store/settings_store.h"
#include "support/files.h"

#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace Qt::StringLiterals;
using kivi::core::parseHotkeyChord;

class HotkeySettingsTests : public QObject {
    Q_OBJECT

private slots:
    void chordsAreStoredInOneOrder_data() {
        QTest::addColumn<QString>("written");
        QTest::addColumn<QString>("stored");
        QTest::newRow("modifiers first") << u"e+Alt+super"_s << u"Super+Alt+E"_s;
        QTest::newRow("one side") << u"Alt_R"_s << u"Alt_R"_s;
        QTest::newRow("twice") << u"Ctrl+ctrl+Space"_s << u"Ctrl+Space"_s;
        QTest::newRow("unknown key") << u"Ctrl+Nope"_s << QString();
        QTest::newRow("nothing") << QString() << QString();
    }

    void chordsAreStoredInOneOrder() {
        QFETCH(QString, written);
        const auto chord = parseHotkeyChord(written);
        QTEST(chord ? chord->storage() : QString(), "stored");
    }

    void absentKeysAreTheDesktopsDefaults() {
        const Settings settings = Settings::fromJson({});
        QVERIFY(!settings.hotkeyChord);
        QVERIFY(!settings.heyKiviChord);
        QVERIFY(!settings.heyKiviMovedNotice);
        QCOMPARE(settings.pasteLastChord, QString());
        QVERIFY(settings.escapeCancelsTake);
        for (const char *key : {"hotkeyChord", "heyKiviChord", "heyKiviMovedNotice", "pasteLastChord",
                                "escapeCancelsTake"})
            QVERIFY2(!settings.toJson().contains(QLatin1String(key)), key);
    }

    void chosenKeysAreKept() {
        const QJsonObject chosen{{u"hotkeyChord"_s, u"Alt+Ctrl+Space"_s},
                                 {u"heyKiviChord"_s, u""_s},
                                 {u"heyKiviMovedNotice"_s, u"Super+Alt+E"_s},
                                 {u"pasteLastChord"_s, u"Super+V"_s},
                                 {u"escapeCancelsTake"_s, false}};
        const Settings settings = Settings::fromJson(chosen);
        QCOMPARE(settings.hotkeyChord, u"Ctrl+Alt+Space"_s);
        QCOMPARE(settings.heyKiviChord, u""_s);
        QCOMPARE(settings.heyKiviMovedNotice, u"Super+Alt+E"_s);
        QCOMPARE(settings.pasteLastChord, u"Super+V"_s);
        QVERIFY(!settings.escapeCancelsTake);
        const Settings again = Settings::fromJson(settings.toJson());
        QCOMPARE(again.toJson(), settings.toJson());
    }

    void aChordThatDoesNotParseCountsAsAbsent() {
        const Settings settings = Settings::fromJson({{u"hotkeyChord"_s, u"Ctrl+Nope"_s},
                                                      {u"heyKiviChord"_s, u"gibberish"_s},
                                                      {u"pasteLastChord"_s, 7},
                                                      {u"heyKiviMovedNotice"_s, true}});
        QVERIFY(!settings.hotkeyChord);
        QVERIFY(!settings.heyKiviChord);
        QVERIFY(!settings.heyKiviMovedNotice);
        QCOMPARE(settings.pasteLastChord, QString());
    }

    void anOlderSettingsFileKeepsEverything() {
        QTemporaryDir dir;
        const QString path = dir.path() + u"/settings.json"_s;
        Settings old;
        old.languageHint = u"hi-IN"_s;
        old.sounds = false;
        old.voiceSendEnabled = true;
        QVERIFY(old.save(path));
        const Settings loaded = Settings::load(path);
        QCOMPARE(loaded.toJson(), old.toJson());
        QVERIFY(!loaded.hotkeyChord);
    }

    void aNullValueGivesTheKeyBackToTheDesktop() {
        QTemporaryDir dir;
        const support::ScopedEnv config("XDG_CONFIG_HOME", dir.path().toUtf8());
        const support::ScopedEnv home("HOME", dir.path().toUtf8());
        SettingsStore store;
        store.apply({{u"hotkeyChord"_s, u"Alt_R"_s}, {u"escapeCancelsTake"_s, false}});
        QCOMPARE(store.current().hotkeyChord, u"Alt_R"_s);
        store.apply({{u"hotkeyChord"_s, QJsonValue::Null}, {u"escapeCancelsTake"_s, true}});
        QVERIFY(!store.current().hotkeyChord);
        QVERIFY(store.current().escapeCancelsTake);
    }
};

QTEST_GUILESS_MAIN(HotkeySettingsTests)
#include "hotkey_settings_tests.moc"
