// The welcome language catalog, copied from Kivi.App/assets/onboarding/languages.json.

#include <QJSValue>
#include <QQmlEngine>
#include <QtTest>

#include <iterator>

class WelcomeLanguageTests : public QObject {
    Q_OBJECT

private:
    QQmlEngine m_engine;

    QJSValue load() {
        const QJSValue loaded = m_engine.importModule(QStringLiteral(":/welcome/Languages.mjs"));
        if (loaded.isError())
            qWarning() << loaded.toString();
        return loaded;
    }
    QJSValue call(const QString &function, const QVariantList &arguments = {}) {
        QJSValueList values;
        for (const auto &argument : arguments)
            values << m_engine.toScriptValue(argument);
        const QJSValue result = load().property(function).call(values);
        if (result.isError())
            qWarning() << function << result.toString();
        return result;
    }
    QString string(const QString &function, const QVariantList &arguments = {}) {
        return call(function, arguments).toString();
    }
    QVariantMap map(const QString &function, const QVariantList &arguments = {}) {
        return call(function, arguments).toVariant().toMap();
    }
    int count(bool secondary, const QString &primary, const QString &search) {
        return call(QStringLiteral("matches"), {secondary, primary, search}).property("length").toInt();
    }

private slots:
    void catalogMatchesTheResource() {
        // languages.json lines 1-145. Roman text from as-IN onward is the English
        // name in that file, so the catalog keeps those samples.
        const QJSValue languages = load().property(QStringLiteral("LANGUAGES"));
        const struct Row { const char *code, *name, *native, *roman; } expected[] = {
        {"", "Auto detect", "नमस्ते, आप कैसे हैं?", "namaste, aap kaise hain?"},
        {"en-IN", "English", "Good morning, how are you?", "Good morning, how are you?"},
        {"hi-IN", "हिन्दी (Hindi)", "नमस्ते, आप कैसे हैं?", "namaste, aap kaise hain?"},
        {"bn-IN", "বাংলা (Bengali)", "নমস্কার, আপনি কেমন আছেন?", "nomoshkar, apni kemon achhen?"},
        {"ta-IN", "தமிழ் (Tamil)", "வணக்கம், எப்படி இருக்கிறீர்கள்?", "vanakkam, eppadi irukkireergal?"},
        {"te-IN", "తెలుగు (Telugu)", "నమస్కారం, మీరు ఎలా ఉన్నారు?", "namaskaram, meeru ela unnaru?"},
        {"mr-IN", "मराठी (Marathi)", "नमस्कार, तुम्ही कसे आहात?", "namaskar, tumhi kase aahat?"},
        {"gu-IN", "ગુજરાતી (Gujarati)", "નમસ્તે, તમે કેમ છો?", "namaste, tame kem cho?"},
        {"kn-IN", "ಕನ್ನಡ (Kannada)", "ನಮಸ್ಕಾರ, ನೀವು ಹೇಗಿದ್ದೀರಿ?", "namaskara, neevu hegiddiri?"},
        {"ml-IN", "മലയാളം (Malayalam)", "നമസ്കാരം, സുഖമാണോ?", "namaskaram, sukhamano?"},
        {"pa-IN", "ਪੰਜਾਬੀ (Punjabi)", "ਸਤ ਸ੍ਰੀ ਅਕਾਲ, ਤੁਸੀਂ ਕਿਵੇਂ ਹੋ?", "sat sri akal, tusi kiven ho?"},
        {"or-IN", "ଓଡ଼ିଆ (Odia)", "ନମସ୍କାର, ଆପଣ କେମିତି ଅଛନ୍ତି?", "namaskar, apana kemiti achhanti?"},
        {"as-IN", "অসমীয়া (Assamese)", "অসমীয়া", "assamese"},
        {"ur-IN", "اردو (Urdu)", "اردو", "urdu"},
        {"sa-IN", "संस्कृतम् (Sanskrit)", "संस्कृतम्", "sanskrit"},
        {"kok-IN", "कोंकणी (Konkani)", "कोंकणी", "konkani"},
        {"mai-IN", "मैथिली (Maithili)", "मैथिली", "maithili"},
        {"mni-IN", "মেইতেই (Manipuri)", "মেইতেই", "manipuri"},
        {"ne-IN", "नेपाली (Nepali)", "नेपाली", "nepali"},
        {"brx-IN", "बड़ो (Bodo)", "बड़ो", "bodo"},
        {"doi-IN", "डोगरी (Dogri)", "डोगरी", "dogri"},
        {"ks-IN", "کٲشُر (Kashmiri)", "کٲشُر", "kashmiri"},
        {"sat-IN", "ᱥᱟᱱᱛᱟᱲᱤ (Santali)", "ᱥᱟᱱᱛᱟᱲᱤ", "santali"},
        {"sd-IN", "سنڌي (Sindhi)", "سنڌي", "sindhi"},
        };
        QCOMPARE(languages.property("length").toInt(), int(std::size(expected)));
        for (int i = 0; i < int(std::size(expected)); ++i) {
            const QJSValue row = languages.property(i);
            const auto &want = expected[i];
            QCOMPARE(row.property("code").toString(), QString::fromUtf8(want.code));
            QCOMPARE(row.property("name").toString(), QString::fromUtf8(want.name));
            QCOMPARE(row.property("native").toString(), QString::fromUtf8(want.native));
            QCOMPARE(row.property("roman").toString(), QString::fromUtf8(want.roman));
        }
    }

    void primaryMenuKeepsValidCodes() {
        // Empty search keeps Auto detect plus the eleven codes a primary hint can store.
        const char *valid[] = {"en-IN", "hi-IN", "ta-IN", "te-IN", "bn-IN", "kn-IN", "mr-IN",
                               "gu-IN", "ml-IN", "pa-IN", "or-IN"};
        const QJSValue offered = call(QStringLiteral("matches"), {false, QString(), QString()});
        QCOMPARE(offered.property("length").toInt(), 12);
        bool empty = false;
        for (int i = 0; i < offered.property("length").toInt(); ++i) {
            const QString code = offered.property(i).property("code").toString();
            if (code.isEmpty()) {
                empty = true;
                QCOMPARE(offered.property(i).property("name").toString(), QStringLiteral("Auto detect"));
                continue;
            }
            bool known = false;
            for (const char *want : valid)
                known = known || code == QLatin1String(want);
            QVERIFY2(known, qPrintable(code));
        }
        QVERIFY(empty);
        for (const char *want : valid) {
            bool found = false;
            for (int i = 0; i < offered.property("length").toInt(); ++i)
                found = found || offered.property(i).property("code").toString() == QLatin1String(want);
            QVERIFY2(found, want);
        }
        QCOMPARE(count(false, QString(), QStringLiteral("assamese")), 0);
        QCOMPARE(count(false, QString(), QStringLiteral("sindhi")), 0);
        QCOMPARE(count(false, QString(), QStringLiteral("zzz")), 0);
    }

    void emptyCodeLabelsDiffer() {
        const QString name = load().property(QStringLiteral("LANGUAGES")).property(0).property("name").toString();
        QCOMPARE(name, QStringLiteral("Auto detect"));
        QCOMPARE(string(QStringLiteral("displayLabel"), {QString(), false}), QStringLiteral("Auto-Detect"));
        QCOMPARE(string(QStringLiteral("optionLabel"), {QString(), false}), QStringLiteral("Auto detect"));
        QCOMPARE(string(QStringLiteral("displayLabel"), {QStringLiteral("en-IN"), false}),
                 QStringLiteral("English"));
        QCOMPARE(string(QStringLiteral("optionLabel"), {QStringLiteral("en-IN"), false}),
                 QStringLiteral("English"));
        QCOMPARE(string(QStringLiteral("displayLabel"), {QString(), true}), QStringLiteral("None"));
        QCOMPARE(string(QStringLiteral("optionLabel"), {QString(), true}), QStringLiteral("None"));
    }

    void secondaryExcludesTheChosenPrimary() {
        const QJSValue list = call(QStringLiteral("matches"), {true, QStringLiteral("as-IN"), QString()});
        QCOMPARE(list.property("length").toInt(), 23);
        bool none = false;
        for (int i = 0; i < list.property("length").toInt(); ++i) {
            const QString code = list.property(i).property("code").toString();
            QVERIFY(code != QStringLiteral("as-IN"));
            none = none || code.isEmpty();
        }
        QVERIFY(none);
        QCOMPARE(count(true, QString(), QString()), 24);
        QCOMPARE(count(true, QStringLiteral("hi-IN"), QString()), 23);
    }

    void defaultsStayOnTheStoredHint() {
        QCOMPARE(map(QStringLiteral("defaults"), {QVariantMap{}}),
                 (QVariantMap{{QStringLiteral("primary"), QString()},
                              {QStringLiteral("secondary"), QStringLiteral("hi-IN")}}));
        QCOMPARE(map(QStringLiteral("defaults"),
                     {QVariantMap{{QStringLiteral("languageHint"), QStringLiteral("ta_in")},
                                  {QStringLiteral("secondaryLanguageHint"), QStringLiteral("en")}}}),
                 (QVariantMap{{QStringLiteral("primary"), QStringLiteral("ta-IN")},
                              {QStringLiteral("secondary"), QStringLiteral("en-IN")}}));
        QCOMPARE(map(QStringLiteral("defaults"),
                     {QVariantMap{{QStringLiteral("languageHint"), QStringLiteral("en-IN")}}}),
                 (QVariantMap{{QStringLiteral("primary"), QStringLiteral("en-IN")},
                              {QStringLiteral("secondary"), QString()}}));
        QCOMPARE(string(QStringLiteral("example"), {QString(), QStringLiteral("hi-IN"), true}),
                 QStringLiteral("namaste, aap kaise hain?"));
        QCOMPARE(string(QStringLiteral("example"), {QStringLiteral("as-IN"), QString(), true}),
                 QStringLiteral("assamese"));
        QVERIFY(call(QStringLiteral("englishOnly"), {QStringLiteral("en-IN"), QString()}).toBool());
        QVERIFY(call(QStringLiteral("choice"), {QStringLiteral("en-IN"), QString(), false, true})
                    .property(QStringLiteral("romanize"))
                    .isNull());
    }
};

QTEST_MAIN(WelcomeLanguageTests)
#include "welcome_language_tests.moc"
