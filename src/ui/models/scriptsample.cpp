#include "ui/models/scriptsample.h"

#include "ui/models/stylefailure.h"
#include "ui/models/text.h"

#include <QRandomGenerator>

#include <iterator>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

const struct {
    const char *language;
    const char *nativeText;
    const char *romanText;
} kSamples[] = {
    {"Hindi", "\u0928\u092e\u0938\u094d\u0924\u0947, \u0906\u092a \u0915\u0948\u0938\u0947 \u0939\u0948\u0902?",
     "namaste, aap kaise hain?"},
    {"Tamil",
     "\u0bb5\u0ba3\u0b95\u0bcd\u0b95\u0bae\u0bcd, \u0b8e\u0baa\u0bcd\u0baa\u0b9f\u0bbf "
     "\u0b87\u0bb0\u0bc1\u0b95\u0bcd\u0b95\u0bbf\u0bb1\u0bc0\u0bb0\u0bcd\u0b95\u0bb3\u0bcd?",
     "vanakkam, eppadi irukkireergal?"},
    {"Telugu",
     "\u0c28\u0c2e\u0c38\u0c4d\u0c15\u0c3e\u0c30\u0c02, \u0c2e\u0c40\u0c30\u0c41 "
     "\u0c0e\u0c32\u0c3e \u0c09\u0c28\u0c4d\u0c28\u0c3e\u0c30\u0c41?",
     "namaskaram, meeru ela unnaru?"},
    {"Bengali",
     "\u09a8\u09ae\u09b8\u09cd\u0995\u09be\u09b0, \u0986\u09aa\u09a8\u09bf "
     "\u0995\u09c7\u09ae\u09a8 \u0986\u099b\u09c7\u09a8?",
     "nomoshkar, apni kemon achhen?"},
    {"Kannada",
     "\u0ca8\u0cae\u0cb8\u0ccd\u0c95\u0cbe\u0cb0, \u0ca8\u0cc0\u0cb5\u0cc1 "
     "\u0cb9\u0cc7\u0c97\u0cbf\u0ca6\u0ccd\u0ca6\u0cc0\u0cb0\u0cbf?",
     "namaskara, neevu hegiddiri?"},
    {"Marathi",
     "\u0928\u092e\u0938\u094d\u0915\u093e\u0930, \u0924\u0941\u092e\u094d\u0939\u0940 "
     "\u0915\u0938\u0947 \u0906\u0939\u093e\u0924?",
     "namaskar, tumhi kase aahat?"},
    {"Gujarati", "\u0aa8\u0aae\u0ab8\u0acd\u0aa4\u0ac7, \u0aa4\u0aae\u0ac7 \u0a95\u0ac7\u0aae \u0a9b\u0acb?",
     "namaste, tame kem cho?"},
    {"Malayalam", "\u0d28\u0d2e\u0d38\u0d4d\u0d15\u0d3e\u0d30\u0d02, \u0d38\u0d41\u0d16\u0d2e\u0d3e\u0d23\u0d4b?",
     "namaskaram, sukhamano?"},
    {"Punjabi",
     "\u0a38\u0a24 \u0a38\u0a4d\u0a30\u0a40 \u0a05\u0a15\u0a3e\u0a32, "
     "\u0a24\u0a41\u0a38\u0a40\u0a02 \u0a15\u0a3f\u0a35\u0a47\u0a02 \u0a39\u0a4b?",
     "sat sri akal, tusi kiven ho?"},
    {"Odia",
     "\u0b28\u0b2e\u0b38\u0b4d\u0b15\u0b3e\u0b30, \u0b06\u0b2a\u0b23 "
     "\u0b15\u0b47\u0b2e\u0b3f\u0b24\u0b3f \u0b05\u0b1b\u0b28\u0b4d\u0b24\u0b3f?",
     "namaskar, apana kemiti achhanti?"},
};

QString shortSample(const QString &text) {
    static const QString stops = u",?\u060c"_s;
    qsizetype cut = 0;
    while (cut < text.size() && !stops.contains(text.at(cut)))
        ++cut;
    return text.left(cut).trimmed();
}

} // namespace

Message ScriptSamples::info() {
    return {QT_TRANSLATE_NOOP("Kivi", "Native writes the language Kivi hears in its own script, like %1. Roman always "
                                      "writes it in English letters, like %2. English words stay as they are.")};
}

QVector<ScriptSample> ScriptSamples::all(ScriptChoice choice) {
    QVector<ScriptSample> samples;
    samples.reserve(int(std::size(kSamples)));
    for (const auto &row : kSamples) {
        ScriptSample entry{QString::fromUtf8(row.language), QString::fromUtf8(row.nativeText),
                           QString::fromUtf8(row.romanText), {}};
        entry.shown = sample(entry, choice);
        samples.append(entry);
    }
    return samples;
}

ScriptSample ScriptSamples::pick(ScriptChoice choice) {
    const QVector<ScriptSample> samples = all(choice);
    return samples.at(QRandomGenerator::global()->bounded(samples.size()));
}

QString ScriptSamples::sample(const ScriptSample &entry, ScriptChoice choice) {
    return shortSample(choice == ScriptChoice::Roman ? entry.romanText : entry.nativeText);
}

Message ScriptSamples::switched(const ScriptSample &entry, ScriptChoice choice) {
    const char *source = choice == ScriptChoice::Roman
                             ? QT_TRANSLATE_NOOP("Kivi", "Dictations will now show up in English letters, like “%1”. "
                                                         "English words stay as they are.")
                             : QT_TRANSLATE_NOOP("Kivi", "Dictations will now show up in their own script, like “%1”. "
                                                         "English words stay as they are.");
    return {source, {sample(entry, choice)}};
}

QString ScriptSamples::switchFailed(ScriptChoice asked, int status, const QString &serverText, bool offline) {
    const char *source =
        asked == ScriptChoice::Roman
            ? QT_TRANSLATE_NOOP("Kivi", "We couldn't switch, so dictation stays in native script.")
            : QT_TRANSLATE_NOOP("Kivi", "We couldn't switch, so dictation stays in roman letters.");
    return shown(StyleFailure::from(status, serverText, offline, {source}));
}

QVariantMap scriptSampleMap(const ScriptSample &entry, const Message &info) {
    const QString native = ScriptSamples::sample(entry, ScriptChoice::Native);
    const QString roman = ScriptSamples::sample(entry, ScriptChoice::Roman);
    Message filled = info;
    if (filled.args.isEmpty())
        filled.args = {native, roman};
    return {{u"language"_s, entry.language},
            {u"nativeText"_s, entry.nativeText},
            {u"romanText"_s, entry.romanText},
            {u"shown"_s, entry.shown},
            {u"info"_s, shown(filled)},
            {u"native"_s, native},
            {u"roman"_s, roman},
            {u"nativeName"_s, shown({QT_TRANSLATE_NOOP("Kivi", "Native script, %1"), {native}})},
            {u"romanName"_s, shown({QT_TRANSLATE_NOOP("Kivi", "Roman script, %1"), {roman}})}};
}

} // namespace kivi::ui
