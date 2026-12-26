#include "ui/models/scriptsample.h"

#include <QtTest>

using namespace Qt::StringLiterals;
using namespace kivi::ui;

class UiScriptSampleTests : public QObject {
    Q_OBJECT

private slots:
    void thereAreTenSamplesCutAtTheirFirstPause() {
        const QVector<ScriptSample> native = ScriptSamples::all(ScriptChoice::Native);
        const QVector<ScriptSample> roman = ScriptSamples::all(ScriptChoice::Roman);
        QCOMPARE(native.size(), 10);
        QCOMPARE(roman.size(), 10);
        QCOMPARE(native.first().language, u"Hindi"_s);
        QCOMPARE(native.first().shown, u"नमस्ते"_s);
        QCOMPARE(roman.first().shown, u"namaste"_s);
        QCOMPARE(ScriptSamples::sample(roman.at(1), ScriptChoice::Roman), u"vanakkam"_s);
    }

    void theInfoShowsBothSamples() {
        const ScriptSample hindi = ScriptSamples::all(ScriptChoice::Native).first();
        const QVariantMap map = scriptSampleMap(hindi, ScriptSamples::info());
        QCOMPARE(map.value(u"info"_s).toString(),
                 u"Native writes the language Kivi hears in its own script, like नमस्ते. Roman always writes it "
                 "in English letters, like namaste. English words stay as they are."_s);
        QCOMPARE(map.value(u"language"_s).toString(), u"Hindi"_s);
        QCOMPARE(map.value(u"native"_s).toString(), u"नमस्ते"_s);
        QCOMPARE(map.value(u"roman"_s).toString(), u"namaste"_s);
        QCOMPARE(map.value(u"nativeName"_s).toString(), u"Native script, नमस्ते"_s);
        QCOMPARE(map.value(u"romanName"_s).toString(), u"Roman script, namaste"_s);
    }

    void aVisitShowsOneOfTheSamples() {
        const ScriptSample picked = ScriptSamples::pick(ScriptChoice::Roman);
        QStringList roman;
        for (const ScriptSample &sample : ScriptSamples::all(ScriptChoice::Roman))
            roman.append(sample.shown);
        QVERIFY(roman.contains(picked.shown));
    }

    void aSavedChoiceSaysWhatDictationWillLookLike() {
        const ScriptSample hindi = ScriptSamples::all(ScriptChoice::Native).first();
        QCOMPARE(ScriptSamples::switched(hindi, ScriptChoice::Roman).english(),
                 u"Dictations will now show up in English letters, like “namaste”. English words stay as they are."_s);
        QCOMPARE(ScriptSamples::switched(hindi, ScriptChoice::Native).english(),
                 u"Dictations will now show up in their own script, like “नमस्ते”. English words stay as they are."_s);
    }

    void aFailedSwitchSaysWhatStays() {
        QCOMPARE(ScriptSamples::switchFailed(ScriptChoice::Roman, 500, {}),
                 u"We couldn't switch, so dictation stays in native script. "
                 "We had a problem on our side. Try again in a moment."_s);
        QCOMPARE(ScriptSamples::switchFailed(ScriptChoice::Native, 0, {}),
                 u"We couldn't switch, so dictation stays in roman letters. "
                 "We couldn't connect. Check your internet and try again."_s);
        QCOMPARE(ScriptSamples::switchFailed(ScriptChoice::Native, 0, {}, true),
                 u"We couldn't switch, so dictation stays in roman letters. "
                 "You're offline. Connect to the internet and try again."_s);
    }
};

QTEST_GUILESS_MAIN(UiScriptSampleTests)
#include "ui_scriptsample_tests.moc"
