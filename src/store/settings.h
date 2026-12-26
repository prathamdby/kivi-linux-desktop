#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

// Everything the user can change that is not part of the account. Stored as
// JSON at ~/.config/kivi/settings.json.
struct Settings {
    // Empty means auto-detect; otherwise one of the Kivi language codes.
    QString languageHint;
    // Empty means the account's default style; otherwise verbatim, casual,
    // formal, or transliteration.
    QString stylePreset;
    QString appearance = QStringLiteral("system");
    bool autoPaste = true;
    bool voiceSendEnabled = false;
    QString voiceSendTrigger = QStringLiteral("send");
    bool voiceSendAutoStop = true;
    bool voiceSendPressEnter = true;
    bool voiceSendAllowTerminals = false;
    bool voiceSendAllowUnverifiedFocus = false;
    // Empty means PipeWire/PulseAudio's default source.
    QString inputDevice;
    bool screenContext = false;
    bool clipboardHistory = false;
    bool incognito = false;
    // Keep failed take audio (100 takes / 1 GiB) so it can be retried.
    bool retainFailedTakeAudio = true;
    int idleTimeoutSecs = 180;
    // "show" rests on screen, "auto" appears while talking, "hide" turns it off.
    QString pillVisibility = QStringLiteral("show");
    QString pillPosition = QStringLiteral("bottom");
    double pillScale = 1.3;
    bool sounds = true;
    // "keepPlaying" leaves background audio alone; "muffle" low-passes music
    // through Kivi's PipeWire filter only while a take is active.
    QString audioWhenDictating = QStringLiteral("keepPlaying");
    // Chords, as HotkeyChord::storage(). Absent: the desktop's default.
    std::optional<QString> hotkeyChord;
    std::optional<QString> heyKiviChord; // empty: off
    std::optional<QString> heyKiviMovedNotice; // the chord Kivi moved Hey Kivi to, until the person is told
    QString pasteLastChord;                    // empty: off
    bool escapeCancelsTake = true;

    QJsonObject toJson() const;
    static Settings fromJson(const QJsonObject &object);
    static Settings load(const QString &path = {});
    bool save(const QString &path = {}) const;

    static QStringList languageHints();
    static QStringList stylePresets();
    static QStringList appearances();
    static QStringList audioWhenDictatingModes();
};
