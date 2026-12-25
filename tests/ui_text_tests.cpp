#include <QCoreApplication>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

#include "ui/models/text.h"
#include "ui/translator.h"

#include "support/files.h"

using namespace Qt::StringLiterals;
using namespace kivi::ui;
using namespace support;

class UiTextTests : public QObject {
    Q_OBJECT

private slots:
    void shownReturnsTheServersRawText() {
        QCOMPARE(shown(Message::text(u"server said this"_s)), u"server said this"_s);
        QCOMPARE(shown(Message{nullptr, {}, u"100%"_s}), u"100%"_s);
        QVERIFY(shown(Message{}).isEmpty());
    }

    void shownFillsTheEnglishCatalogText() {
        QCOMPARE(shown(Message{"%2 then %1", {u"A"_s, u"B"_s}, u"raw"_s}), u"B then A"_s);
        QCOMPARE(shown(Message{QT_TRANSLATE_NOOP("Kivi", "Today"), {}, u"raw"_s}), u"Today"_s);
    }

    void shownTranslatesWhenACatalogIsInstalled() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "da\n"));
        QVERIFY(write(dir.path() + "/da.json", R"({"Today": "I dag", "%1 left": "%1 tilbage"})"));
        Translator translator(dir.path() + "/language", dir.path());
        QCoreApplication::installTranslator(&translator);

        QCOMPARE(shown(Message{QT_TRANSLATE_NOOP("Kivi", "Today"), {}, u"raw"_s}), u"I dag"_s);
        QCOMPARE(shown(Message{"%1 left", {u"3"_s}, {}}), u"3 tilbage"_s);
        QCoreApplication::removeTranslator(&translator);
    }

    void groupedUsesIndianDigitGroups() {
        QCOMPARE(grouped(0), u"0"_s);
        QCOMPARE(grouped(999), u"999"_s);
        QCOMPARE(grouped(1000), u"1,000"_s);
        QCOMPARE(grouped(1234), u"1,234"_s);
        QCOMPARE(grouped(10000), u"10,000"_s);
        QCOMPARE(grouped(100000), u"1,00,000"_s);
        QCOMPARE(grouped(1000000), u"10,00,000"_s);
        QCOMPARE(grouped(1234567), u"12,34,567"_s);
        QCOMPARE(grouped(10000000), u"1,00,00,000"_s);
        QCOMPARE(grouped(-1000), u"-1,000"_s);
        QCOMPARE(grouped(-1234567), u"-12,34,567"_s);
    }

    void countedUsesOneOnlyForASingleItem() {
        QCOMPARE(counted(1, "take", "takes"), u"1 take"_s);
        QCOMPARE(counted(0, "take", "takes"), u"0 takes"_s);
        QCOMPARE(counted(1200, "word", "words"), u"1,200 words"_s);
        QCOMPARE(counted(-1, "take", "takes"), u"-1 takes"_s);
    }

    void countedTranslatesTheWord() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "da\n"));
        QVERIFY(write(dir.path() + "/da.json", R"({"take": "optagelse", "takes": "optagelser"})"));
        Translator translator(dir.path() + "/language", dir.path());
        QCoreApplication::installTranslator(&translator);

        QCOMPARE(counted(1, "take", "takes"), u"1 optagelse"_s);
        QCOMPARE(counted(2, "take", "takes"), u"2 optagelser"_s);
        QCoreApplication::removeTranslator(&translator);
    }

    void collapsedJoinsWhitespaceRuns() {
        QCOMPARE(collapsed(u"  hello\nworld\tthere  "_s), u"hello world there"_s);
        QCOMPARE(collapsed({}), QString());
        QCOMPARE(collapsed(u"  a\t\nb  "_s), u"a b"_s);
        QCOMPARE(collapsed(u"a\u2028b\u2029c"_s), u"a b c"_s);
        QCOMPARE(collapsed(u"a\u00a0b"_s), u"a\u00a0b"_s);
    }

    void shortenedCutsToGraphemes() {
        QCOMPARE(shortened(u"hello"_s, 5), u"hello"_s);
        QCOMPARE(shortened(u"hello"_s, 8), u"hello"_s);
        QCOMPARE(shortened(u"hello"_s, 2), u"he"_s);
        QCOMPARE(shortened(u"hello"_s, 0), QString());
        QCOMPARE(shortened(u"hello"_s, -3), QString());
        QCOMPARE(shortened({}, 2), QString());

        const QString combining = QString::fromUtf8("a\u0301b");
        QCOMPARE(shortened(combining, 1), QString::fromUtf8("a\u0301"));
        QCOMPARE(shortened(u"👍👍"_s, 1), u"👍"_s);
        QCOMPARE(shortened(QString::fromUtf8("👨‍👩‍👧‍👦x"), 1), QString::fromUtf8("👨‍👩‍👧‍👦"));
    }
};

QTEST_GUILESS_MAIN(UiTextTests)
#include "ui_text_tests.moc"
