#include "ui/models/shortcutrows.h"

#include <QtTest>

using namespace Qt::StringLiterals;
using kivi::ui::ShortcutRow;
using kivi::ui::shortcutRowMap;

namespace {

ShortcutRow signOff() {
    ShortcutRow row;
    row.id = u"s1"_s;
    row.trigger = u"My sign-off"_s;
    row.replacement = u"Warm regards,\n\n  Pranav  "_s;
    return row;
}

QStringList texts(const QVariant &segments) {
    QStringList out;
    for (const QVariant &segment : segments.toList()) {
        const QVariantMap map = segment.toMap();
        const QString text = map.value(u"text"_s).toString();
        out.append(map.value(u"match"_s).toBool() ? u'[' + text + u']' : text);
    }
    return out;
}

} // namespace

class ShortcutRowsTests : public QObject {
    Q_OBJECT

private slots:
    void rowCarriesItsNumberAndTexts() {
        const QVariantMap row = shortcutRowMap(signOff(), 2, {});
        QCOMPARE(row.value(u"id"_s).toString(), u"s1"_s);
        QCOMPARE(row.value(u"number"_s).toString(), u"2."_s);
        QCOMPARE(texts(row.value(u"trigger"_s)), QStringList({u"My sign-off"_s}));
        QCOMPARE(texts(row.value(u"preview"_s)), QStringList({u"Warm regards,\nPranav"_s}));
    }

    void rowMarksTheSearchedText() {
        const QVariantMap row = shortcutRowMap(signOff(), 1, u" sign "_s);
        QCOMPARE(texts(row.value(u"trigger"_s)), QStringList({u"My "_s, u"[sign]"_s, u"-off"_s}));
        QCOMPARE(texts(row.value(u"preview"_s)), QStringList({u"Warm regards,\nPranav"_s}));

        const QVariantMap warm = shortcutRowMap(signOff(), 1, u"warm"_s);
        QCOMPARE(texts(warm.value(u"preview"_s)), QStringList({u"[Warm]"_s, u" regards,\nPranav"_s}));
    }

    void aFarMatchStartsThePreview() {
        ShortcutRow far = signOff();
        far.replacement = u"one\ntwo\nthree\nthe target"_s;
        const QVariantMap row = shortcutRowMap(far, 1, u"target"_s);
        QCOMPARE(texts(row.value(u"preview"_s)), QStringList({u"\u2026the "_s, u"[target]"_s}));
        QCOMPARE(row.value(u"name"_s).toString(), u"My sign-off. one\ntwo\nthree\nthe target"_s);
    }

    void rowNamesThePhraseAndTheWholeText() {
        const QVariantMap row = shortcutRowMap(signOff(), 1, {});
        QCOMPARE(row.value(u"name"_s).toString(), u"My sign-off. Warm regards,\nPranav"_s);
        QCOMPARE(row.value(u"help"_s).toString(), u"Opens the shortcut to edit"_s);
        QVERIFY(row.value(u"inactiveHint"_s).toString().isEmpty());
        QVERIFY(row.value(u"importedHint"_s).toString().isEmpty());
    }

    void unusedAndImportedRowsSayWhy() {
        ShortcutRow row = signOff();
        row.active = false;
        row.imported = true;
        const QVariantMap map = shortcutRowMap(row, 1, {});
        QCOMPARE(map.value(u"inactiveHint"_s).toString(), u"Not in use"_s);
        QCOMPARE(map.value(u"importedHint"_s).toString(), u"Imported from Wispr Flow"_s);
    }
};

QTEST_GUILESS_MAIN(ShortcutRowsTests)
#include "ui_shortcutrows_tests.moc"
