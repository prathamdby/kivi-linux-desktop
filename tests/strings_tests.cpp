// The catalogs and the translator.

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickStyle>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "ui/translator.h"

#include "support/fake_servers.h"
#include "support/files.h"

using namespace Qt::StringLiterals;
using namespace support;

namespace {

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (QDirIterator it(folder, {"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
        const QFileInfo info = it.nextFileInfo();
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                const bool noop = word == "QT_TRANSLATE_NOOP";
                if ((word != "qsTr" && word != "tr" && !noop) || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (noop && i < code.size() && code[i] == '"') {
                    QString context;
                    literal(&context);
                    skipSpace();
                    if (i < code.size() && code[i] == ',')
                        ++i;
                    skipSpace();
                }
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

bool hasLetter(const QString &text) {
    for (const QChar ch : text)
        if (ch.isLetter())
            return true;
    return false;
}

QString readQuoted(const QString &code, qsizetype *i) {
    const QChar quote = code[*i];
    QString text;
    for (++*i; *i < code.size() && code[*i] != quote; ++*i) {
        if (code[*i] == '\\' && *i + 1 < code.size()) {
            const QChar escaped = code[++*i];
            text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
            continue;
        }
        text += code[*i];
    }
    if (*i < code.size())
        ++*i;
    return text;
}

// The product name is not a sentence. Every other quoted sentence given straight is.
QStringList straightSentences(const QString &folder) {
    const QStringList names{u"ToolTip.text"_s, u"Accessible.description"_s, u"Accessible.name"_s, u"placeholderText"_s,
                            u"text"_s};
    QStringList problems;
    auto ident = [](QChar ch) { return ch.isLetterOrNumber() || ch == u'_'; };
    for (QDirIterator it(folder, {"*.qml"}, QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
        const QFileInfo info = it.nextFileInfo();
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        for (qsizetype i = 0; i < code.size();) {
            if (code.mid(i, 2) == u"//"_s) {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
                continue;
            }
            if (code.mid(i, 2) == u"/*"_s) {
                i = code.indexOf(u"*/"_s, i + 2);
                if (i < 0)
                    break;
                i += 2;
                continue;
            }
            if (code[i] == '"' || code[i] == '\'') {
                readQuoted(code, &i);
                continue;
            }
            bool consumed = false;
            for (const QString &name : names) {
                if (!code.mid(i).startsWith(name))
                    continue;
                if (i > 0 && (ident(code[i - 1]) || code[i - 1] == '.'))
                    continue;
                const qsizetype end = i + name.size();
                if (end < code.size() && ident(code[end]))
                    continue;
                consumed = true;
                qsizetype j = end;
                while (j < code.size() && code[j].isSpace())
                    ++j;
                if (j >= code.size() || code[j] != ':') {
                    i = end;
                    break;
                }
                ++j;
                while (j < code.size() && code[j].isSpace())
                    ++j;
                if (j >= code.size() || (code[j] != '"' && code[j] != '\'')) {
                    i = j;
                    break;
                }
                const QString literal = readQuoted(code, &j);
                while (j < code.size() && code[j].isSpace() && code[j] != '\n')
                    ++j;
                const bool straight = j >= code.size() || code[j] == '\n' || code[j] == ';' || code[j] == ','
                                      || code[j] == '}' || code[j] == ']' || code[j] == ')'
                                      || code.mid(j, 2) == u"//"_s || code.mid(j, 2) == u"/*"_s;
                if (straight && literal != u"Kivi" && hasLetter(literal)) {
                    problems << info.fileName() + ":" + QString::number(code.left(i).count('\n') + 1) + ": " + name
                                    + ": " + literal;
                }
                i = j;
                break;
            }
            if (!consumed)
                ++i;
        }
    }
    return problems;
}

} // namespace

class StringsTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QStringLiteral(KIVI_TEST_DATA_DIR "/../src");
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/ui/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QStringLiteral(KIVI_TEST_DATA_DIR "/../src/ui/i18n");
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void quotedSentenceIsNotGivenStraight() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/Bad.qml",
                      "Item { text: \"Sign in please\"\n placeholderText: \"Add a rule\" }\n"));
        QVERIFY(write(dir.path() + "/Tip.qml",
                      "Item { ToolTip.text: \"Copy this take\"\n Accessible.name: \"Save\" }\n"));
        QVERIFY(write(dir.path() + "/Good.qml",
                      "Item { text: qsTr(\"Sign in please\")\n text: \"• \" + model.text }\n"));
        QVERIFY(write(dir.path() + "/Name.qml", "Item { text: \"Kivi\"\n Accessible.name: \"Kivi\" }\n"));
        QVERIFY(write(dir.path() + "/Script.qml",
                      "Item { function f() { const text = row.text : \"Save the day\"; } }\n"));

        const QStringList bad = straightSentences(dir.path());
        QVERIFY(bad.filter(u"Bad.qml"_s).size() >= 2);
        QVERIFY(bad.filter(u"Tip.qml"_s).size() >= 2);
        QVERIFY(bad.filter(u"Good.qml"_s).isEmpty());
        QVERIFY(bad.filter(u"Name.qml"_s).isEmpty());
        QVERIFY(bad.filter(u"Script.qml"_s).isEmpty());

        const QString sources = QStringLiteral(KIVI_TEST_DATA_DIR "/../src/ui/qml");
        const QStringList problems = straightSentences(sources);
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }
};

QTEST_MAIN(StringsTests)
#include "strings_tests.moc"
