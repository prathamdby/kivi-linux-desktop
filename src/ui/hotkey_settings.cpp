#include "ui/hotkey_settings.h"

using Kivi::HotkeyChord;

namespace {

const QString kTalkKey = QStringLiteral("hotkeyChord");
const QString kHeyKey = QStringLiteral("heyKiviChord");
const QString kPasteKey = QStringLiteral("pasteLastChord");
const QString kEscapeKey = QStringLiteral("escapeCancelsTake");
const QString kMovedKey = QStringLiteral("heyKiviMovedNotice");
const QString kRegistrationUnavailable = QStringLiteral("Shortcut registration is unavailable.");

QString riskName(Kivi::HotkeyRisk risk)
{
    switch (risk) {
    case Kivi::HotkeyRisk::Blocked: return QStringLiteral("blocked");
    case Kivi::HotkeyRisk::Warn: return QStringLiteral("warn");
    case Kivi::HotkeyRisk::Ok: break;
    }
    return QStringLiteral("ok");
}

} // namespace

HotkeySettings::HotkeySettings(QObject *parent) : QObject(parent)
{
    refreshNotes();
}

HotkeyChord HotkeySettings::talk() const
{
    const std::optional<HotkeyChord> stored =
        m_talkStored ? Kivi::parseHotkeyChord(*m_talkStored) : std::nullopt;
    return stored ? *stored : m_defaultTalk;
}

std::optional<HotkeyChord> HotkeySettings::heyKivi() const
{
    if (m_heyStored && m_heyStored->isEmpty())
        return std::nullopt;
    const std::optional<HotkeyChord> stored =
        m_heyStored ? Kivi::parseHotkeyChord(*m_heyStored) : std::nullopt;
    return stored ? *stored : m_defaultHeyKivi;
}

QString HotkeySettings::heyKiviChord() const
{
    const std::optional<HotkeyChord> chord = heyKivi();
    return chord ? chord->storage() : QString();
}

void HotkeySettings::setDefaultTalk(const QString &chord)
{
    if (const std::optional<HotkeyChord> parsed = Kivi::parseHotkeyChord(chord)) {
        m_defaultTalk = *parsed;
        refreshNotes();
    }
}

void HotkeySettings::setDefaultHeyKivi(const QString &chord)
{
    if (const std::optional<HotkeyChord> parsed = Kivi::parseHotkeyChord(chord)) {
        m_defaultHeyKivi = *parsed;
        refreshNotes();
    }
}

QString HotkeySettings::pasteLastMessage() const
{
    return m_pasteError.isEmpty() ? Kivi::pasteLastHeadsUp(m_pasteLast) : m_pasteError;
}

QString HotkeySettings::resetTooltip() const
{
    return QStringLiteral("Reset to ") + m_defaultTalk.describe();
}

QString HotkeySettings::doubleTapKeycap() const
{
    return QStringLiteral("double-tap ") + talk().describe().toLower();
}

QString HotkeySettings::escapeCaption() const
{
    return m_escapeCancelsTake
        ? QStringLiteral("While you're talking, esc is Kivi's — the app you're in won't get it.")
        : QStringLiteral("Esc goes to the app you're in, as usual. Double-tap your Kivi key to cancel.");
}

void HotkeySettings::load(const QVariantMap &stored)
{
    const auto text = [&](const QString &key) -> std::optional<QString> {
        return stored.contains(key) ? std::optional<QString>(stored.value(key).toString()) : std::nullopt;
    };
    m_talkStored = text(kTalkKey);
    m_pasteLast = text(kPasteKey).value_or(QString());
    m_pasteError.clear();
    m_escapeCancelsTake = stored.value(kEscapeKey, true).toBool();
    m_movedChord = text(kMovedKey).value_or(QString());
    const Kivi::HeyKiviBinding binding = Kivi::loadHeyKiviBinding(text(kHeyKey), talk(), m_defaultHeyKivi);
    m_heyStored = binding.stored;
    if (binding.repaired) {
        storeHeyKivi(binding.stored);
        m_movedChord = binding.chord->storage();
        store(kMovedKey, m_movedChord);
    }
    refreshNotes();
}

QString HotkeySettings::takeMovedNotice()
{
    if (m_movedChord.isEmpty())
        return {};
    const std::optional<HotkeyChord> moved = Kivi::parseHotkeyChord(m_movedChord);
    m_movedChord.clear();
    store(kMovedKey, QVariant());
    return moved && heyKivi() ? Kivi::heyKiviMovedNotice(*moved) : QString();
}

void HotkeySettings::storeHeyKivi(const std::optional<QString> &value)
{
    store(kHeyKey, value ? QVariant(*value) : QVariant());
}

void HotkeySettings::commitTalk(const QString &chord)
{
    const std::optional<HotkeyChord> next = Kivi::parseHotkeyChord(chord);
    if (!next)
        return;
    if (const std::optional<HotkeyChord> hey = heyKivi()) {
        const QString refusal = Kivi::hotkeySettingsRefusal(*next, *hey, false);
        if (!refusal.isEmpty()) {
            refreshNotes(refusal);
            emit notePrompted(QStringLiteral("talk"));
            return;
        }
    }
    m_talkStored = next->storage();
    store(kTalkKey, *m_talkStored);
    emit talkBindingRequested(*m_talkStored);
    refreshNotes();
    emit notePrompted(QStringLiteral("talk"));
}

void HotkeySettings::resetTalk()
{
    m_talkStored.reset();
    store(kTalkKey, QVariant());
    emit talkBindingRequested(talkChord());
    const std::optional<HotkeyChord> hey = heyKivi();
    if (hey && !Kivi::hotkeySettingsRefusal(talk(), *hey, true).isEmpty()) {
        m_heyStored = Kivi::loadHeyKiviBinding(m_heyStored, talk(), m_defaultHeyKivi).stored;
        storeHeyKivi(m_heyStored);
        bindHeyKivi();
    }
    refreshNotes();
}

void HotkeySettings::commitHeyKivi(const QString &chord)
{
    const std::optional<HotkeyChord> next = Kivi::parseHotkeyChord(chord);
    if (!next)
        return;
    const QString refusal = Kivi::hotkeySettingsRefusal(talk(), *next, true);
    if (!refusal.isEmpty()) {
        refreshNotes({}, refusal);
        emit notePrompted(QStringLiteral("heyKivi"));
        return;
    }
    m_heyStored = next->storage();
    storeHeyKivi(m_heyStored);
    bindHeyKivi();
    refreshNotes();
    emit notePrompted(QStringLiteral("heyKivi"));
}

void HotkeySettings::clearHeyKivi()
{
    m_heyStored = QString(QLatin1String(""));
    storeHeyKivi(m_heyStored);
    bindHeyKivi();
    refreshNotes();
}

bool HotkeySettings::registerPasteLast(const QString &chord, QString *error)
{
    return m_registrar && m_registrar(chord, error);
}

void HotkeySettings::commitPasteLast(const QString &chord)
{
    const std::optional<HotkeyChord> paste = Kivi::parseHotkeyChord(chord);
    QString error;
    if (!paste || !Kivi::isValidPasteLastChord(*paste, talk(), heyKivi())) {
        m_pasteError = QStringLiteral("Choose a modifier plus one key, different from your talk shortcuts.");
    } else if (registerPasteLast(paste->storage(), &error)) {
        m_pasteLast = paste->storage();
        m_pasteError.clear();
        store(kPasteKey, m_pasteLast);
    } else {
        m_pasteError = error.isEmpty() ? kRegistrationUnavailable : error;
    }
    emit changed();
}

void HotkeySettings::clearPasteLast()
{
    QString ignored;
    registerPasteLast(QString(), &ignored);
    m_pasteLast.clear();
    m_pasteError.clear();
    store(kPasteKey, QVariant());
    emit changed();
}

void HotkeySettings::setPasteLastError(const QString &error)
{
    m_pasteError = error;
    emit changed();
}

void HotkeySettings::setEscapeCancelsTake(bool on)
{
    m_escapeCancelsTake = on;
    store(kEscapeKey, on);
    emit changed();
}

void HotkeySettings::resetPane()
{
    m_talkStored.reset();
    m_heyStored.reset();
    store(kTalkKey, QVariant());
    storeHeyKivi(std::nullopt);
    emit talkBindingRequested(talkChord());
    bindHeyKivi();
    clearPasteLast();
    setEscapeCancelsTake(true);
    refreshNotes();
}

void HotkeySettings::captureVerdict(const QString &row, const QVariantMap &verdict)
{
    const QString blocked = verdict.value(QStringLiteral("risk")).toString() == QLatin1String("blocked")
        ? verdict.value(QStringLiteral("message")).toString()
        : QString();
    if (row == QLatin1String("talk"))
        refreshNotes(blocked);
    else if (row == QLatin1String("heyKivi"))
        refreshNotes({}, blocked);
}

QString HotkeySettings::talkNote() const
{
    const Kivi::HotkeyVerdict verdict = Kivi::assessHotkeyChord(talk(), m_defaultTalk, m_defaultHeyKivi);
    return verdict.risk == Kivi::HotkeyRisk::Warn ? verdict.message : QString();
}

QString HotkeySettings::heyNote() const
{
    const std::optional<HotkeyChord> hey = heyKivi();
    if (!hey)
        return {};
    QString note = Kivi::hotkeySettingsRefusal(talk(), *hey, true);
    if (note.isEmpty())
        note = Kivi::hotkeyOverlapWarning(talk(), *hey);
    if (note.isEmpty()) {
        const Kivi::HotkeyVerdict verdict = Kivi::assessHotkeyChord(*hey, m_defaultTalk, m_defaultHeyKivi);
        if (verdict.risk == Kivi::HotkeyRisk::Warn)
            note = verdict.message;
    }
    return note;
}

void HotkeySettings::refreshNotes(const QString &kiviRefusal, const QString &heyKiviRefusal)
{
    m_kiviNote = kiviRefusal.isEmpty() ? talkNote() : kiviRefusal;
    m_heyKiviNote = heyKiviRefusal.isEmpty() ? heyNote() : heyKiviRefusal;
    emit changed();
}

QString HotkeySettings::tokenForKey(int key, int nativeScanCode) const
{
    return Kivi::hotkeyTokenForKey(key, static_cast<quint32>(nativeScanCode));
}

QString HotkeySettings::compose(const QStringList &tokens) const
{
    const std::optional<HotkeyChord> chord = Kivi::makeHotkeyChord(tokens);
    return chord ? chord->storage() : QString();
}

QString HotkeySettings::describe(const QString &chord) const
{
    const std::optional<HotkeyChord> parsed = Kivi::parseHotkeyChord(chord);
    return parsed ? parsed->describe() : QString();
}

QVariantMap HotkeySettings::assess(const QString &chord) const
{
    Kivi::HotkeyVerdict verdict;
    if (const std::optional<HotkeyChord> parsed = Kivi::parseHotkeyChord(chord))
        verdict = Kivi::assessHotkeyChord(*parsed, m_defaultTalk, m_defaultHeyKivi);
    return {{QStringLiteral("risk"), riskName(verdict.risk)}, {QStringLiteral("message"), verdict.message}};
}
