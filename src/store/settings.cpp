#include "store/settings.h"

#include "core/hotkey_chords.h"
#include "core/paths.h"
#include "core/trigger.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace {

const QStringList kLanguageHints = {
    QStringLiteral("en-IN"), QStringLiteral("hi-IN"), QStringLiteral("ta-IN"), QStringLiteral("te-IN"),
    QStringLiteral("bn-IN"), QStringLiteral("kn-IN"), QStringLiteral("mr-IN"), QStringLiteral("gu-IN"),
    QStringLiteral("ml-IN"), QStringLiteral("pa-IN"), QStringLiteral("or-IN"),
};

const QStringList kStylePresets = {
    QStringLiteral("verbatim"),
    QStringLiteral("casual"),
    QStringLiteral("formal"),
    QStringLiteral("transliteration"),
};

const QStringList kAppearances = {
    QStringLiteral("system"),
    QStringLiteral("light"),
    QStringLiteral("dark"),
};

const QStringList kPillVisibilities = {
    QStringLiteral("show"),
    QStringLiteral("auto"),
    QStringLiteral("hide"),
};

const QStringList kPillPositions = {
    QStringLiteral("bottom"),
    QStringLiteral("top"),
};

const QStringList kAudioWhenDictatingModes = {
    QStringLiteral("keepPlaying"),
    QStringLiteral("lower"),
    QStringLiteral("mute"),
    QStringLiteral("pause"),
    QStringLiteral("muffle"),
};

// A chord that does not parse counts as absent.
std::optional<QString> chordIn(const QJsonObject &object, const QString &key) {
    const std::optional<kivi::core::HotkeyChord> chord = kivi::core::parseHotkeyChord(object.value(key).toString());
    return chord ? std::optional<QString>(chord->storage()) : std::nullopt;
}

} // namespace

QStringList Settings::languageHints() {
    return kLanguageHints;
}

QStringList Settings::stylePresets() {
    return kStylePresets;
}

QStringList Settings::appearances() {
    return kAppearances;
}

QStringList Settings::audioWhenDictatingModes() {
    return kAudioWhenDictatingModes;
}

QJsonObject Settings::toJson() const {
    QJsonObject json{
        {QStringLiteral("languageHint"), languageHint},
        {QStringLiteral("stylePreset"), stylePreset},
        {QStringLiteral("appearance"), appearance},
        {QStringLiteral("autoPaste"), autoPaste},
        {QStringLiteral("voiceSendEnabled"), voiceSendEnabled},
        {QStringLiteral("voiceSendTrigger"), voiceSendTrigger},
        {QStringLiteral("voiceSendAutoStop"), voiceSendAutoStop},
        {QStringLiteral("voiceSendPressEnter"), voiceSendPressEnter},
        {QStringLiteral("voiceSendAllowTerminals"), voiceSendAllowTerminals},
        {QStringLiteral("voiceSendAllowUnverifiedFocus"), voiceSendAllowUnverifiedFocus},
        {QStringLiteral("inputDevice"), inputDevice},
        {QStringLiteral("screenContext"), screenContext},
        {QStringLiteral("clipboardHistory"), clipboardHistory},
        {QStringLiteral("incognito"), incognito},
        {QStringLiteral("retainFailedTakeAudio"), retainFailedTakeAudio},
        {QStringLiteral("idleTimeoutSecs"), idleTimeoutSecs},
        {QStringLiteral("pillVisibility"), pillVisibility},
        {QStringLiteral("pillPosition"), pillPosition},
        {QStringLiteral("pillScale"), pillScale},
        {QStringLiteral("sounds"), sounds},
        {QStringLiteral("audioWhenDictating"), audioWhenDictating},
    };
    // The key settings are written only once they differ from the defaults.
    if (hotkeyChord)
        json.insert(QStringLiteral("hotkeyChord"), *hotkeyChord);
    if (heyKiviChord)
        json.insert(QStringLiteral("heyKiviChord"), *heyKiviChord);
    if (heyKiviMovedNotice)
        json.insert(QStringLiteral("heyKiviMovedNotice"), *heyKiviMovedNotice);
    if (!pasteLastChord.isEmpty())
        json.insert(QStringLiteral("pasteLastChord"), pasteLastChord);
    if (!escapeCancelsTake)
        json.insert(QStringLiteral("escapeCancelsTake"), false);
    return json;
}

Settings Settings::fromJson(const QJsonObject &object) {
    Settings settings;
    const QString language = object.value(QStringLiteral("languageHint")).toString();
    settings.languageHint = kLanguageHints.contains(language) ? language : QString();
    const QString style = object.value(QStringLiteral("stylePreset")).toString();
    settings.stylePreset = kStylePresets.contains(style) ? style : QString();
    const QString appearance = object.value(QStringLiteral("appearance")).toString();
    settings.appearance = kAppearances.contains(appearance) ? appearance : QStringLiteral("system");
    settings.autoPaste = object.value(QStringLiteral("autoPaste")).toBool(true);
    settings.voiceSendEnabled = object.value(QStringLiteral("voiceSendEnabled")).toBool(false);
    if (object.contains(QStringLiteral("voiceSendTrigger"))) {
        const QString trigger = object.value(QStringLiteral("voiceSendTrigger")).toString();
        if (Kivi::isValidVoiceSendTrigger(trigger)) {
            settings.voiceSendTrigger = Kivi::normalizeVoiceSendTrigger(trigger);
        } else {
            // A corrupt saved trigger must never arm Enter through the default.
            settings.voiceSendTrigger = QStringLiteral("send");
            settings.voiceSendEnabled = false;
        }
    }
    settings.voiceSendAutoStop = object.value(QStringLiteral("voiceSendAutoStop")).toBool(true);
    settings.voiceSendPressEnter = object.value(QStringLiteral("voiceSendPressEnter")).toBool(true);
    settings.voiceSendAllowTerminals =
        object.value(QStringLiteral("voiceSendAllowTerminals")).toBool(false);
    settings.voiceSendAllowUnverifiedFocus =
        object.value(QStringLiteral("voiceSendAllowUnverifiedFocus")).toBool(false);
    settings.inputDevice = object.value(QStringLiteral("inputDevice")).toString().trimmed();
    settings.screenContext = object.value(QStringLiteral("screenContext")).toBool(false);
    settings.clipboardHistory = object.value(QStringLiteral("clipboardHistory")).toBool(false);
    settings.incognito = object.value(QStringLiteral("incognito")).toBool(false);
    settings.retainFailedTakeAudio = object.value(QStringLiteral("retainFailedTakeAudio")).toBool(true);
    const int idle = object.value(QStringLiteral("idleTimeoutSecs")).toInt(180);
    settings.idleTimeoutSecs = qBound(30, idle, 1800);
    const QString visibility = object.value(QStringLiteral("pillVisibility")).toString();
    settings.pillVisibility = kPillVisibilities.contains(visibility) ? visibility : QStringLiteral("show");
    const QString position = object.value(QStringLiteral("pillPosition")).toString();
    settings.pillPosition = kPillPositions.contains(position) ? position : QStringLiteral("bottom");
    const double scale = object.value(QStringLiteral("pillScale")).toDouble(1.3);
    settings.pillScale = qIsFinite(scale) ? qBound(0.8, scale, 1.6) : 1.3;
    settings.sounds = object.value(QStringLiteral("sounds")).toBool(true);
    const QString audioMode = object.value(QStringLiteral("audioWhenDictating")).toString();
    settings.audioWhenDictating = kAudioWhenDictatingModes.contains(audioMode)
                                      ? audioMode
                                      : QStringLiteral("keepPlaying");
    settings.hotkeyChord = chordIn(object, QStringLiteral("hotkeyChord"));
    const QJsonValue heyKivi = object.value(QStringLiteral("heyKiviChord"));
    settings.heyKiviChord = heyKivi.isString() && heyKivi.toString().isEmpty()
                                ? std::optional<QString>(QString())
                                : chordIn(object, QStringLiteral("heyKiviChord"));
    settings.heyKiviMovedNotice = chordIn(object, QStringLiteral("heyKiviMovedNotice"));
    settings.pasteLastChord = chordIn(object, QStringLiteral("pasteLastChord")).value_or(QString());
    settings.escapeCancelsTake = object.value(QStringLiteral("escapeCancelsTake")).toBool(true);
    return settings;
}

Settings Settings::load(const QString &path) {
    const QString file = path.isEmpty() ? KiviPaths::settingsFile() : path;
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return Settings();
    const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
    return document.isObject() ? fromJson(document.object()) : Settings();
}

bool Settings::save(const QString &path) const {
    const QString file = path.isEmpty() ? KiviPaths::settingsFile() : path;
    KiviPaths::ensureDir(QFileInfo(file).absolutePath());
    QSaveFile output(file);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly))
        return false;
    output.write(QJsonDocument(toJson()).toJson(QJsonDocument::Indented));
    return output.commit();
}
