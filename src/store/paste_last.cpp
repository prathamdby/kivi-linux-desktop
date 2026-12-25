#include "store/paste_last.h"

#include "core/paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QPointer>
#include <QSaveFile>
#include <QStringList>
#include <QTimer>

namespace Kivi {

namespace {

bool modifierBit(const QString &token, int *bit) {
    const QString lower = token.toLower();
    if (lower == QStringLiteral("ctrl") || lower == QStringLiteral("control"))
        *bit = KeyChord::Ctrl;
    else if (lower == QStringLiteral("alt"))
        *bit = KeyChord::Alt;
    else if (lower == QStringLiteral("shift"))
        *bit = KeyChord::Shift;
    else if (lower == QStringLiteral("super") || lower == QStringLiteral("meta")
             || lower == QStringLiteral("mod4"))
        *bit = KeyChord::Super;
    else
        return false;
    return true;
}

std::optional<QString> keyToken(const QString &token) {
    const QString lower = token.toLower();
    struct NamedKey {
        const char *name;
        const char *canonical;
    };
    static const NamedKey named[] = {
        {"space", "Space"},       {"enter", "Enter"},       {"return", "Enter"},
        {"tab", "Tab"},           {"esc", "Esc"},           {"escape", "Esc"},
        {"backspace", "Backspace"}, {"delete", "Delete"},   {"del", "Delete"},
        {"insert", "Insert"},     {"ins", "Insert"},        {"home", "Home"},
        {"end", "End"},           {"pageup", "PageUp"},     {"pgup", "PageUp"},
        {"pagedown", "PageDown"}, {"pgdn", "PageDown"},     {"up", "Up"},
        {"arrowup", "Up"},        {"down", "Down"},         {"arrowdown", "Down"},
        {"left", "Left"},         {"arrowleft", "Left"},    {"right", "Right"},
        {"arrowright", "Right"},
    };
    for (const NamedKey &key : named) {
        if (lower == QLatin1String(key.name))
            return QString::fromLatin1(key.canonical);
    }
    if (lower.startsWith(QLatin1Char('f')) && lower.size() >= 2 && lower.size() <= 3) {
        bool ok = false;
        const int number = lower.mid(1).toInt(&ok);
        if (ok && number >= 1 && number <= 12)
            return QStringLiteral("F%1").arg(number);
    }
    if (token.size() == 1) {
        const ushort code = token.at(0).unicode();
        if (code >= 'a' && code <= 'z')
            return QString(QChar(code - 'a' + 'A'));
        if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9') || (code >= 0x21 && code <= 0x7e))
            return QString(token.at(0));
    }
    return std::nullopt;
}

} // namespace

QString PasteLastText::settingsRowLabel() {
    return QStringLiteral("Paste last content");
}

QString PasteLastText::settingsDescription() {
    return QStringLiteral("Re-insert your last Kivi text where the cursor is.");
}

QString PasteLastText::sheetRowLabel() {
    return QStringLiteral("Paste your last take");
}

QString PasteLastText::invalidChordMessage() {
    return QStringLiteral("Choose a modifier plus one key, different from your talk shortcuts.");
}

QString PasteLastText::bindFailedMessage() {
    return QStringLiteral("Choose a modifier plus one key that is not already in use.");
}

QString PasteLastText::bindConflictMessage() {
    return QStringLiteral("That shortcut is already in use. Choose another.");
}

QString PasteLastText::registrationUnavailableMessage() {
    return QStringLiteral("Shortcut registration is unavailable.");
}

QString PasteLastText::pasteSwitchedOffMessage() {
    return QStringLiteral("Pasting is switched off for now. Copy it from Clipboard instead.");
}

QString PasteLastText::pasteFailedMessage() {
    return QStringLiteral("Couldn\u2019t paste here \u2014 focus an editable field and try again.");
}

QString PasteLastText::manualCopyBannerMessage() {
    return QStringLiteral("the paste may still appear. check the console before pasting again.");
}

std::optional<KeyChord> parseKeyChord(const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return std::nullopt;
    const QStringList parts = trimmed.split(QLatin1Char('+'));
    KeyChord chord;
    bool haveKey = false;
    for (const QString &rawPart : parts) {
        const QString part = rawPart.trimmed();
        if (part.isEmpty())
            return std::nullopt;
        int bit = 0;
        if (modifierBit(part, &bit)) {
            if (chord.modifiers & bit)
                return std::nullopt;
            chord.modifiers |= bit;
            continue;
        }
        const std::optional<QString> key = keyToken(part);
        if (!key || haveKey)
            return std::nullopt;
        chord.key = *key;
        haveKey = true;
    }
    if (chord.modifiers == 0 || !haveKey)
        return std::nullopt;
    return chord;
}

QString formatKeyChord(const KeyChord &chord) {
    if (!chord.isValid())
        return QString();
    QStringList parts;
    if (chord.modifiers & KeyChord::Ctrl)
        parts.append(QStringLiteral("Ctrl"));
    if (chord.modifiers & KeyChord::Super)
        parts.append(QStringLiteral("Super"));
    if (chord.modifiers & KeyChord::Alt)
        parts.append(QStringLiteral("Alt"));
    if (chord.modifiers & KeyChord::Shift)
        parts.append(QStringLiteral("Shift"));
    parts.append(chord.key);
    return parts.join(QLatin1Char('+'));
}

bool isValidPasteLastChord(const QString &storage) {
    return parseKeyChord(storage).has_value();
}

QString validatePasteLastChord(const QString &storage, const PasteLastReservedChords &reserved) {
    const std::optional<KeyChord> candidate = parseKeyChord(storage);
    if (!candidate)
        return PasteLastText::invalidChordMessage();
    const QStringList others{reserved.talk, reserved.edit, reserved.heyKivi};
    for (const QString &value : others) {
        if (value.trimmed().isEmpty())
            continue;
        const std::optional<KeyChord> other = parseKeyChord(value);
        if (!other) {
            if (value.trimmed().compare(storage.trimmed(), Qt::CaseInsensitive) == 0)
                return PasteLastText::invalidChordMessage();
            continue;
        }
        if (candidate->key == other->key
            && (candidate->modifiers & other->modifiers) == other->modifiers)
            return PasteLastText::invalidChordMessage();
    }
    return QString();
}

PasteLastSettingsFile::PasteLastSettingsFile(const QString &settingsFile)
    : m_path(settingsFile.isEmpty() ? KiviPaths::settingsFile() : settingsFile) {}

QString PasteLastSettingsFile::chord() const {
    QFile input(m_path);
    if (!input.open(QIODevice::ReadOnly))
        return QString();
    const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
    if (!document.isObject())
        return QString();
    const QJsonValue value = document.object().value(QStringLiteral("pasteLastChord"));
    return value.isString() ? value.toString() : QString();
}

bool PasteLastSettingsFile::setChord(const QString &chord) {
    const QString directory = QFileInfo(m_path).absolutePath();
    if (!directory.isEmpty())
        KiviPaths::ensureDir(directory);
    QJsonObject root;
    QFile input(m_path);
    if (input.open(QIODevice::ReadOnly)) {
        const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
        input.close();
        if (document.isObject())
            root = document.object();
    }
    if (chord.trimmed().isEmpty())
        root.insert(QStringLiteral("pasteLastChord"), QJsonValue(QJsonValue::Null));
    else
        root.insert(QStringLiteral("pasteLastChord"), chord);
    QSaveFile output(m_path);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly))
        return false;
    output.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!output.commit())
        return false;
    m_lastError.clear();
    return true;
}

QString PasteLastSettingsFile::lastError() const {
    return m_lastError;
}

bool PasteLastEligibility::permitted() const {
    if (!signedIn || replayOpen || borrowedInput)
        return false;
    return takePhase == PasteLastTakePhase::Rest || takePhase == PasteLastTakePhase::Idle
           || takePhase == PasteLastTakePhase::Done || takePhase == PasteLastTakePhase::EditDone;
}

PasteLastController::PasteLastController(PasteLastDeps deps, QObject *parent)
    : QObject(parent), m_deps(std::move(deps)) {
    const QString chord = storedChord();
    if (!chord.isEmpty()) {
        bool bound = false;
        if (m_deps.hotkey) {
            try {
                bound = m_deps.hotkey->bind(chord) == HotkeyBindResult::Bound;
            } catch (...) {
                bound = false;
            }
        }
        if (!bound)
            setError(PasteLastText::bindConflictMessage());
    }
}

PasteLastController::~PasteLastController() {
    if (!m_disposed) {
        m_disposed = true;
        if (m_deps.hotkey) {
            try {
                m_deps.hotkey->bind(QString());
            } catch (...) {
            }
        }
    }
}

QString PasteLastController::error() const {
    return m_error;
}

PasteLastResult PasteLastController::lastResult() const {
    return m_lastResult;
}

bool PasteLastController::busy() const {
    return m_busy;
}

bool PasteLastController::disposed() const {
    return m_disposed;
}

int PasteLastController::suspensionCount() const {
    return m_suspensions;
}

int PasteLastController::injectionHoldCount() const {
    return m_injectionHolds;
}

QString PasteLastController::storedChord() const {
    return m_deps.settings ? m_deps.settings->chord() : QString();
}

bool PasteLastController::safeBind(const QString &chord) {
    if (!m_deps.hotkey)
        return false;
    try {
        return m_deps.hotkey->bind(chord) == HotkeyBindResult::Bound;
    } catch (...) {
        return false;
    }
}

bool PasteLastController::restoreStoredBinding() {
    const QString chord = storedChord();
    if (!m_deps.hotkey)
        return chord.isEmpty();
    return safeBind(chord);
}

void PasteLastController::setError(const QString &error) {
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

void PasteLastController::setLastResult(PasteLastResult result) {
    if (m_lastResult == result)
        return;
    m_lastResult = result;
    emit stateChanged();
}

bool PasteLastController::bind(const QString &chord) {
    if (m_disposed)
        return false;
    const QString trimmed = chord.trimmed();
    HotkeyBindResult result = HotkeyBindResult::Unavailable;
    if (m_deps.hotkey) {
        try {
            result = m_deps.hotkey->bind(trimmed);
        } catch (...) {
            result = HotkeyBindResult::Unavailable;
        }
    }
    if (result != HotkeyBindResult::Bound) {
        if (m_deps.hotkey) {
            if (m_suspensions > 0 || m_injectionHolds > 0)
                safeBind(QString());
            else
                safeBind(storedChord());
        }
        setError(result == HotkeyBindResult::Unavailable
                     ? PasteLastText::registrationUnavailableMessage()
                     : PasteLastText::bindFailedMessage());
        emit stateChanged();
        return false;
    }
    if (!trimmed.isEmpty() && (m_suspensions > 0 || m_injectionHolds > 0))
        safeBind(QString());
    if (m_deps.settings && !m_deps.settings->setChord(trimmed)) {
        if (m_suspensions > 0 || m_injectionHolds > 0)
            safeBind(QString());
        else
            safeBind(storedChord());
        emit stateChanged();
        return false;
    }
    setError(QString());
    emit stateChanged();
    return true;
}

void PasteLastController::suspend() {
    if (m_disposed)
        return;
    ++m_suspensions;
    if (m_deps.hotkey)
        safeBind(QString());
    emit stateChanged();
}

void PasteLastController::resume() {
    if (m_suspensions <= 0)
        return;
    --m_suspensions;
    if (m_suspensions == 0 && m_injectionHolds <= 0 && !m_disposed) {
        if (!restoreStoredBinding())
            setError(PasteLastText::bindConflictMessage());
    }
    emit stateChanged();
}

bool PasteLastController::beginInjectionHold() {
    if (m_disposed)
        return false;
    if (storedChord().isEmpty())
        return false;
    if (m_injectionHolds == 0 && m_suspensions == 0) {
        if (!safeBind(QString()))
            return false;
    }
    ++m_injectionHolds;
    emit stateChanged();
    return true;
}

void PasteLastController::endInjectionHold() {
    if (m_injectionHolds <= 0)
        return;
    if (m_deps.timer) {
        QPointer<PasteLastController> self(this);
        m_deps.timer->schedule(InjectionReleaseDelayMs, [self]() {
            if (self)
                self->releaseInjectionHoldNow();
        });
    } else {
        QTimer::singleShot(InjectionReleaseDelayMs, this, [this]() { releaseInjectionHoldNow(); });
    }
}

void PasteLastController::releaseInjectionHoldNow() {
    if (m_injectionHolds <= 0)
        return;
    --m_injectionHolds;
    if (m_injectionHolds == 0 && m_suspensions <= 0 && !m_disposed) {
        if (!restoreStoredBinding())
            setError(PasteLastText::bindConflictMessage());
    }
    emit stateChanged();
}

void PasteLastController::dispose() {
    if (m_disposed)
        return;
    m_disposed = true;
    if (m_deps.hotkey) {
        try {
            m_deps.hotkey->bind(QString());
        } catch (...) {
        }
    }
    emit stateChanged();
}

bool PasteLastController::currentForPaste(const KiviRingToken &token) const {
    if (m_disposed || m_suspensions > 0)
        return false;
    if (!m_deps.isCurrent || !m_deps.isCurrent(token))
        return false;
    const PasteLastEligibility again =
        m_deps.eligibility ? m_deps.eligibility() : PasteLastEligibility{};
    return again.permitted();
}

void PasteLastController::completePaste(quint64 attempt, PasteOutcome outcome) {
    if (attempt != m_attempt || !m_busy)
        return;
    m_busy = false;
    if (m_disposed) {
        emit stateChanged();
        return;
    }
    switch (outcome) {
    case PasteOutcome::Delivered:
        setError(QString());
        setLastResult(PasteLastResult::Delivered);
        break;
    case PasteOutcome::DeliveryUncertain: {
        const QString banner = PasteLastText::manualCopyBannerMessage();
        setError(banner);
        setLastResult(PasteLastResult::ManualCopy);
        emit manualCopyBannerRequested(banner);
        break;
    }
    case PasteOutcome::SwitchedOff:
        setError(PasteLastText::pasteSwitchedOffMessage());
        setLastResult(PasteLastResult::SwitchedOff);
        break;
    case PasteOutcome::SecureFieldBlocked:
    case PasteOutcome::Failed:
    default:
        setError(PasteLastText::pasteFailedMessage());
        setLastResult(PasteLastResult::Failed);
        break;
    }
    emit stateChanged();
}

void PasteLastController::paste() {
    if (m_busy || m_disposed || m_suspensions > 0)
        return;
    try {
        const PasteLastEligibility eligibility =
            m_deps.eligibility ? m_deps.eligibility() : PasteLastEligibility{};
        if (!eligibility.permitted()) {
            setLastResult(PasteLastResult::NotPermitted);
            return;
        }
        const std::optional<KiviRingSnapshot> snapshot =
            m_deps.snapshot ? m_deps.snapshot() : std::nullopt;
        if (!snapshot || snapshot->text.isEmpty()) {
            setLastResult(PasteLastResult::StoreEmpty);
            return;
        }
        const std::optional<PasteLastTarget> target =
            m_deps.frontmost ? m_deps.frontmost() : std::nullopt;
        if (!target || !target->pasteable()) {
            setLastResult(target && target->ownProcess ? PasteLastResult::NotPermitted
                                                       : PasteLastResult::Failed);
            return;
        }
        if (!currentForPaste(snapshot->token)) {
            setLastResult(PasteLastResult::Failed);
            return;
        }
        m_busy = true;
        emit stateChanged();
        if (m_deps.beforePaste) {
            try {
                m_deps.beforePaste(*target);
            } catch (...) {
            }
        }
        const quint64 attempt = ++m_attempt;
        if (!m_deps.insert) {
            completePaste(attempt, PasteOutcome::Failed);
            return;
        }
        const QString text = snapshot->text;
        const PasteLastTarget pasteTarget = *target;
        auto done = [this, attempt](PasteOutcome outcome) { completePaste(attempt, outcome); };
        try {
            m_deps.insert(text, pasteTarget, done);
        } catch (...) {
            completePaste(attempt, PasteOutcome::Failed);
        }
    } catch (...) {
        if (m_busy) {
            m_busy = false;
            ++m_attempt;
        }
        setError(PasteLastText::pasteFailedMessage());
        setLastResult(PasteLastResult::Failed);
        emit stateChanged();
    }
}

PasteLastSettingsModel::PasteLastSettingsModel(Deps deps, QObject *parent)
    : QObject(parent), m_deps(std::move(deps)) {
    m_chord = m_deps.settings ? m_deps.settings->chord() : QString();
    m_error = m_deps.controller ? m_deps.controller->error() : QString();
}

QString PasteLastSettingsModel::chord() const {
    return m_chord;
}

QString PasteLastSettingsModel::error() const {
    return m_error;
}

bool PasteLastSettingsModel::clearVisible() const {
    return !m_chord.trimmed().isEmpty();
}

bool PasteLastSettingsModel::showsInShortcutsSheet() const {
    return isValidPasteLastChord(m_chord);
}

QString PasteLastSettingsModel::formattedChord() const {
    const std::optional<KeyChord> parsed = parseKeyChord(m_chord);
    return parsed ? formatKeyChord(*parsed) : QString();
}

PasteLastSheetRow PasteLastSettingsModel::sheetRow() const {
    PasteLastSheetRow row;
    const std::optional<KeyChord> parsed = parseKeyChord(m_chord);
    if (!parsed)
        return row;
    row.visible = true;
    row.title = PasteLastText::sheetRowLabel();
    row.chord = formatKeyChord(*parsed);
    return row;
}

PasteLastReservedChords PasteLastSettingsModel::reservedChords() const {
    return m_deps.reserved;
}

void PasteLastSettingsModel::setReservedChords(const PasteLastReservedChords &reserved) {
    m_deps.reserved = reserved;
}

void PasteLastSettingsModel::setError(const QString &error) {
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

bool PasteLastSettingsModel::submitChord(const QString &chord) {
    const QString validation = validatePasteLastChord(chord, m_deps.reserved);
    if (!validation.isEmpty()) {
        setError(validation);
        return false;
    }
    const std::optional<KeyChord> parsed = parseKeyChord(chord);
    if (!parsed) {
        setError(PasteLastText::invalidChordMessage());
        return false;
    }
    const QString canonical = formatKeyChord(*parsed);
    if (!m_deps.controller) {
        setError(PasteLastText::registrationUnavailableMessage());
        return false;
    }
    if (!m_deps.controller->bind(canonical)) {
        const QString controllerError = m_deps.controller->error();
        setError(controllerError.isEmpty() ? PasteLastText::registrationUnavailableMessage()
                                           : controllerError);
        return false;
    }
    const QString previous = m_chord;
    m_chord = m_deps.settings ? m_deps.settings->chord() : canonical;
    setError(QString());
    if (previous != m_chord)
        emit chordChanged();
    return true;
}

void PasteLastSettingsModel::clear() {
    if (m_deps.controller)
        m_deps.controller->bind(QString());
    if (m_deps.settings)
        m_deps.settings->setChord(QString());
    const QString previous = m_chord;
    m_chord = m_deps.settings ? m_deps.settings->chord() : QString();
    setError(QString());
    if (previous != m_chord)
        emit chordChanged();
}

void PasteLastSettingsModel::reset() {
    clear();
}

QString PasteLastSettingsModel::settingsRowLabel() {
    return PasteLastText::settingsRowLabel();
}

QString PasteLastSettingsModel::settingsDescription() {
    return PasteLastText::settingsDescription();
}

QString PasteLastSettingsModel::sheetRowLabel() {
    return PasteLastText::sheetRowLabel();
}

} // namespace Kivi
