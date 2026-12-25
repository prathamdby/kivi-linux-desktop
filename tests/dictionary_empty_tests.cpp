#include "ui/models/dictionaryempty.h"

#include <QString>
#include <QtTest>

using namespace Qt::StringLiterals;

namespace {

QString searchSentence(const QString &query) {
    return u"Nothing matches "_s + QChar(0x201C) + query + QChar(0x201D)
           + u". Try a wrong form or part of the word."_s;
}

} // namespace

class DictionaryEmptyTests : public QObject {
    Q_OBJECT

private slots:
    void hidesWhenARowIsVisible() {
        QVERIFY(!kivi::ui::DictionaryEmpty(true, true, QString()).copy());
        QVERIFY(!kivi::ui::DictionaryEmpty(true, true, u"metro"_s).copy());
        QVERIFY(!kivi::ui::DictionaryEmpty(true, true, u"   "_s).copy());
        QVERIFY(!kivi::ui::DictionaryEmpty(true, false, u"metro"_s).copy());
    }

    void hidesWhenThereAreNoItems() {
        QVERIFY(!kivi::ui::DictionaryEmpty(false, false, QString()).copy());
        QVERIFY(!kivi::ui::DictionaryEmpty(false, false, u"metro"_s).copy());
        QVERIFY(!kivi::ui::DictionaryEmpty(false, false, u"   "_s).copy());
    }

    void categorySentenceWhenTheQueryIsEmpty() {
        const kivi::ui::DictionaryEmpty empty(false, true, QString());
        const auto copy = empty.copy();
        QVERIFY(copy);
        QCOMPARE(QString::fromUtf8(copy->title.source), u"No matching words"_s);
        QCOMPARE(QString::fromUtf8(copy->subtitle.source), u"Nothing in these categories yet."_s);
        QCOMPARE(QString::fromUtf8(copy->action.source), u"Show all words"_s);
        QCOMPARE(copy->title.english(), u"No matching words"_s);
        QCOMPARE(copy->subtitle.english(), u"Nothing in these categories yet."_s);
        QCOMPARE(copy->action.english(), u"Show all words"_s);
        QVERIFY(copy->subtitle.args.isEmpty());
    }

    void searchSentenceKeepsTheTypedQuery() {
        const QString format = u"Nothing matches "_s + QChar(0x201C) + u"%1"_s + QChar(0x201D)
                               + u". Try a wrong form or part of the word."_s;
        const QStringList queries{u"metro"_s, u"   "_s, u" nama "_s};
        for (const QString &query : queries) {
            const kivi::ui::DictionaryEmpty empty(false, true, query);
            const auto copy = empty.copy();
            QVERIFY(copy);
            QVERIFY(copy->subtitle.source);
            QCOMPARE(QString::fromUtf8(copy->subtitle.source), format);
            QCOMPARE(copy->subtitle.args, QStringList{query});
            const QString sentence = copy->subtitle.english();
            QCOMPARE(sentence, searchSentence(query));
            QCOMPARE(copy->title.english(), u"No matching words"_s);
            QCOMPARE(copy->action.english(), u"Clear search"_s);
            QCOMPARE(sentence.at(sentence.indexOf(query) - 1).unicode(), ushort(0x201C));
            QCOMPARE(sentence.at(sentence.indexOf(query) + query.size()).unicode(), ushort(0x201D));
        }
    }
};

QTEST_GUILESS_MAIN(DictionaryEmptyTests)
#include "dictionary_empty_tests.moc"
