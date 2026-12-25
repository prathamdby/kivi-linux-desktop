#include "ui/models/hotkeysettings.h"

#include "ui/models/hotkeyrules.h"
#include "ui/models/text.h"

#include <QPointer>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

const QString kTalkKey = u"hotkeyChord"_s;
const QString kHeyKey = u"heyKiviChord"_s;
const QString kPasteKey = u"pasteLastChord"_s;
const QString kEscapeKey = u"escapeCancelsTake"_s;
const QString kMovedKey = u"heyKiviMovedNotice"_s;

using kivi::core::HotkeyChord;

QString riskName(HotkeyRisk risk) {
    switch (risk) {
    case HotkeyRisk::Blocked: return u"blocked"_s;
    case HotkeyRisk::Warn: return u"warn"_s;
    case HotkeyRisk::Ok: break;
    }
    return u"ok"_s;
}

QVariant storedValue(const std::optional<QString> &value) {
    return value ? QVariant(*value) : QVariant();
}

HotkeyChord talkOf(const std::optional<QString> &stored, const HotkeyChord &fallback) {
    const std::optional<HotkeyChord> parsed = stored ? kivi::core::parseHotkeyChord(*stored) : std::nullopt;
    return parsed ? *parsed : fallback;
}

std::optional<HotkeyChord> heyOf(const std::optional<QString> &stored, const HotkeyChord &fallback) {
    if (stored && stored->isEmpty())
        return std::nullopt;
    const std::optional<HotkeyChord> parsed = stored ? kivi::core::parseHotkeyChord(*stored) : std::nullopt;
    return parsed ? *parsed : std::optional<HotkeyChord>(fallback);
}

QString steadyTalkNote(const HotkeyChord &talk) {
    const HotkeyVerdict verdict = HotkeyRules::assess(talk);
    return verdict.risk == HotkeyRisk::Warn ? shown(verdict.message) : QString();
}

QString steadyHeyNote(const HotkeyChord &talk, const std::optional<HotkeyChord> &hey) {
    if (!hey)
        return {};
    const Message refused = HotkeyRules::refusal(talk, *hey, true);
    if (!refused.isEmpty())
        return shown(refused);
    const Message overlap = HotkeyRules::overlap(talk, *hey);
    if (!overlap.isEmpty())
        return shown(overlap);
    return steadyTalkNote(*hey);
}

} // namespace

HotkeySettings::HotkeySettings(QObject *parent)
    : QObject(parent), m_defaultTalk(kivi::core::defaultTalkChord()), m_defaultHey(kivi::core::defaultHeyKiviChord()) {
    refreshNotes();
}

void HotkeySettings::setDefaults(const HotkeyChord &talk, const HotkeyChord &hey) {
    m_defaultTalk = talk;
    m_defaultHey = hey;
    refreshNotes();
}

QString HotkeySettings::talkChord() const {
    return talkOf(m_talkStored, m_defaultTalk).storage();
}

QString HotkeySettings::heyKiviChord() const {
    const std::optional<HotkeyChord> chord = heyOf(m_heyStored, m_defaultHey);
    return chord ? chord->storage() : QString();
}

QString HotkeySettings::resetTooltip() const {
    return shown(Message{QT_TRANSLATE_NOOP("Kivi", "Reset to %1"), {shown(HotkeyRules::describe(m_defaultTalk))}, {}});
}

QString HotkeySettings::doubleTapKeycap() const {
    const QString talk = shown(HotkeyRules::describe(talkOf(m_talkStored, m_defaultTalk)));
    return shown(Message{QT_TRANSLATE_NOOP("Kivi", "double-tap %1"), {talk.toLower()}, {}});
}

QString HotkeySettings::escapeCaption() const {
    const char *caption =
        m_escapeCancelsTake
            ? QT_TRANSLATE_NOOP("Kivi", "While you're talking, esc is Kivi's — the app you're in won't get it.")
            : QT_TRANSLATE_NOOP("Kivi",
                                "Esc goes to the app you're in, as usual. Double-tap your Kivi key to cancel.");
    return shown(Message{caption, {}, {}});
}

void HotkeySettings::load(const QVariantMap &stored) {
    const QPointer<HotkeySettings> self(this);
    const auto text = [&](const QString &key) -> std::optional<QString> {
        return stored.contains(key) ? std::optional<QString>(stored.value(key).toString()) : std::nullopt;
    };
    m_talkStored = text(kTalkKey);
    m_pasteLast = text(kPasteKey).value_or(QString());
    m_pasteError.clear();
    m_escapeCancelsTake = stored.value(kEscapeKey, true).toBool();
    m_moved = text(kMovedKey).value_or(QString());
    const HotkeyRules::HeyBinding binding = HotkeyRules::loadHey(text(kHeyKey), talkOf(m_talkStored, m_defaultTalk),
                                                                 m_defaultHey);
    m_heyStored = binding.stored;
    if (binding.repaired) {
        m_moved = binding.chord->storage();
        const QString moved = m_moved;
        emit storeRequested(kHeyKey, storedValue(binding.stored));
        if (!self)
            return;
        emit storeRequested(kMovedKey, moved);
        if (!self)
            return;
    }
    refreshNotes();
}

QString HotkeySettings::takeMovedNotice() {
    if (m_moved.isEmpty())
        return {};
    const QPointer<HotkeySettings> self(this);
    const std::optional<HotkeyChord> moved = kivi::core::parseHotkeyChord(m_moved);
    m_moved.clear();
    emit storeRequested(kMovedKey, QVariant());
    if (!self || !moved || !heyOf(m_heyStored, m_defaultHey))
        return {};
    return shown(heyMovedNotice(*moved));
}

void HotkeySettings::commitTalk(const QString &chord) {
    const std::optional<HotkeyChord> next = kivi::core::parseHotkeyChord(chord);
    if (!next)
        return;
    if (const std::optional<HotkeyChord> hey = heyOf(m_heyStored, m_defaultHey)) {
        const Message refused = HotkeyRules::refusal(*next, *hey, false);
        if (!refused.isEmpty()) {
            m_kiviNote = shown(refused);
            m_heyKiviNote = steadyHeyNote(talkOf(m_talkStored, m_defaultTalk), hey);
            emit changed();
            return;
        }
    }
    const QPointer<HotkeySettings> self(this);
    const QString storage = next->storage();
    m_talkStored = storage;
    emit storeRequested(kTalkKey, storage);
    if (!self)
        return;
    emit talkBindingRequested(storage);
    if (self)
        refreshNotes();
}

void HotkeySettings::resetTalk() {
    const QPointer<HotkeySettings> self(this);
    m_talkStored.reset();
    emit storeRequested(kTalkKey, QVariant());
    if (!self)
        return;
    emit talkBindingRequested(talkChord());
    if (!self)
        return;
    const HotkeyRules::HeyBinding binding = HotkeyRules::loadHey(m_heyStored, talkOf(m_talkStored, m_defaultTalk),
                                                                 m_defaultHey);
    if (binding.repaired) {
        m_heyStored = binding.stored;
        emit storeRequested(kHeyKey, storedValue(binding.stored));
        if (!self)
            return;
        emit heyKiviBindingRequested(heyKiviChord());
        if (!self)
            return;
    }
    refreshNotes();
}

void HotkeySettings::commitHeyKivi(const QString &chord) {
    const std::optional<HotkeyChord> next = kivi::core::parseHotkeyChord(chord);
    if (!next)
        return;
    const HotkeyChord talk = talkOf(m_talkStored, m_defaultTalk);
    const Message refused = HotkeyRules::refusal(talk, *next, true);
    if (!refused.isEmpty()) {
        m_heyKiviNote = shown(refused);
        m_kiviNote = steadyTalkNote(talk);
        emit changed();
        return;
    }
    const QPointer<HotkeySettings> self(this);
    const QString storage = next->storage();
    m_heyStored = storage;
    emit storeRequested(kHeyKey, storage);
    if (!self)
        return;
    emit heyKiviBindingRequested(storage);
    if (self)
        refreshNotes();
}

void HotkeySettings::clearHeyKivi() {
    const QPointer<HotkeySettings> self(this);
    m_heyStored = QString();
    emit storeRequested(kHeyKey, QString());
    if (!self)
        return;
    emit heyKiviBindingRequested(QString());
    if (self)
        refreshNotes();
}

void HotkeySettings::commitPasteLast(const QString &chord) {
    const std::optional<HotkeyChord> paste = kivi::core::parseHotkeyChord(chord);
    if (!paste || !HotkeyRules::pasteLastOk(*paste, talkOf(m_talkStored, m_defaultTalk),
                                            heyOf(m_heyStored, m_defaultHey))) {
        m_pasteError = shown(Message{QT_TRANSLATE_NOOP(
            "Kivi", "Choose a modifier plus one key, different from your talk shortcuts."), {}, {}});
        emit changed();
        return;
    }
    const QPointer<HotkeySettings> self(this);
    const QString storage = paste->storage();
    m_pasteError.clear();
    emit pasteLastBindingRequested(storage);
    if (!self || !m_pasteError.isEmpty())
        return;
    m_pasteLast = storage;
    emit storeRequested(kPasteKey, storage);
    if (self)
        emit changed();
}

void HotkeySettings::clearPasteLast() {
    const QPointer<HotkeySettings> self(this);
    emit pasteLastBindingRequested(QString());
    if (!self)
        return;
    m_pasteLast.clear();
    m_pasteError.clear();
    emit storeRequested(kPasteKey, QVariant());
    if (self)
        emit changed();
}

void HotkeySettings::setPasteLastError(const QString &error) {
    m_pasteError = error.isEmpty()
                       ? shown(Message{QT_TRANSLATE_NOOP("Kivi", "Shortcut registration is unavailable."), {}, {}})
                       : error;
    emit changed();
}

void HotkeySettings::setEscapeCancelsTake(bool on) {
    const QPointer<HotkeySettings> self(this);
    m_escapeCancelsTake = on;
    emit storeRequested(kEscapeKey, on);
    if (self)
        emit changed();
}

void HotkeySettings::resetPane() {
    const QPointer<HotkeySettings> self(this);
    m_talkStored.reset();
    m_heyStored.reset();
    emit storeRequested(kTalkKey, QVariant());
    if (!self)
        return;
    emit storeRequested(kHeyKey, QVariant());
    if (!self)
        return;
    emit talkBindingRequested(talkChord());
    if (!self)
        return;
    emit heyKiviBindingRequested(heyKiviChord());
    if (!self)
        return;
    clearPasteLast();
    if (!self)
        return;
    setEscapeCancelsTake(true);
    if (self)
        refreshNotes();
}

QString HotkeySettings::tokenForKey(int key, int nativeScanCode) const {
    return kivi::core::hotkeyTokenForKey(key, static_cast<quint32>(nativeScanCode));
}

QString HotkeySettings::compose(const QStringList &tokens) const {
    const std::optional<HotkeyChord> chord = kivi::core::makeHotkeyChord(tokens);
    return chord ? chord->storage() : QString();
}

QString HotkeySettings::describe(const QString &chord) const {
    const std::optional<HotkeyChord> parsed = kivi::core::parseHotkeyChord(chord);
    return parsed ? shown(HotkeyRules::describe(*parsed)) : QString();
}

QVariantMap HotkeySettings::assess(const QString &chord) const {
    HotkeyVerdict verdict;
    if (const std::optional<HotkeyChord> parsed = kivi::core::parseHotkeyChord(chord))
        verdict = HotkeyRules::assess(*parsed);
    return {{u"risk"_s, riskName(verdict.risk)}, {u"message"_s, shown(verdict.message)}};
}

void HotkeySettings::refreshNotes() {
    const HotkeyChord talk = talkOf(m_talkStored, m_defaultTalk);
    m_kiviNote = steadyTalkNote(talk);
    m_heyKiviNote = steadyHeyNote(talk, heyOf(m_heyStored, m_defaultHey));
    emit changed();
}

} // namespace kivi::ui
