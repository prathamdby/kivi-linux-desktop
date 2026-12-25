#pragma once

#include "core/hotkey_chords.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>

#include <functional>
#include <optional>

// State and rules of Settings > Shortcuts. It owns no storage and binds no keys:
// it asks for both through signals and the paste-last registrar.
class HotkeySettings : public QObject {
    Q_OBJECT
    // Set both before load(); they depend on what the desktop can bind.
    Q_PROPERTY(QString defaultTalk READ defaultTalk WRITE setDefaultTalk NOTIFY changed)
    Q_PROPERTY(QString defaultHeyKivi READ defaultHeyKivi WRITE setDefaultHeyKivi NOTIFY changed)
    Q_PROPERTY(QString talkChord READ talkChord NOTIFY changed)
    Q_PROPERTY(QString heyKiviChord READ heyKiviChord NOTIFY changed)
    Q_PROPERTY(QString pasteLastChord READ pasteLastChord NOTIFY changed)
    Q_PROPERTY(bool escapeCancelsTake READ escapeCancelsTake NOTIFY changed)
    Q_PROPERTY(QString kiviNote READ kiviNote NOTIFY changed)
    Q_PROPERTY(QString heyKiviNote READ heyKiviNote NOTIFY changed)
    Q_PROPERTY(QString pasteLastMessage READ pasteLastMessage NOTIFY changed)
    Q_PROPERTY(QString resetTooltip READ resetTooltip NOTIFY changed)
    Q_PROPERTY(QString doubleTapKeycap READ doubleTapKeycap NOTIFY changed)
    Q_PROPERTY(QString escapeCaption READ escapeCaption NOTIFY changed)

public:
    // Registers the paste-last chord ("" unbinds). Returns false on failure and
    // may describe it in *error.
    using PasteLastRegistrar = std::function<bool(const QString &chord, QString *error)>;

    explicit HotkeySettings(QObject *parent = nullptr);

    void setPasteLastRegistrar(PasteLastRegistrar registrar) { m_registrar = std::move(registrar); }

    QString defaultTalk() const { return m_defaultTalk.storage(); }
    void setDefaultTalk(const QString &chord);
    QString defaultHeyKivi() const { return m_defaultHeyKivi.storage(); }
    void setDefaultHeyKivi(const QString &chord);
    QString talkChord() const { return talk().storage(); }
    QString heyKiviChord() const;
    QString pasteLastChord() const { return m_pasteLast; }
    bool escapeCancelsTake() const { return m_escapeCancelsTake; }
    QString kiviNote() const { return m_kiviNote; }
    QString heyKiviNote() const { return m_heyKiviNote; }
    QString pasteLastMessage() const;
    QString resetTooltip() const;
    QString doubleTapKeycap() const;
    QString escapeCaption() const;

    // Reads hotkeyChord, heyKiviChord, pasteLastChord and escapeCancelsTake;
    // absent keys mean the defaults. A colliding Hey Kivi key is replaced and
    // heyKiviMovedNotice is stored.
    Q_INVOKABLE void load(const QVariantMap &stored);
    // The one-time sentence about a replaced Hey Kivi key, or "".
    Q_INVOKABLE QString takeMovedNotice();

    Q_INVOKABLE void commitTalk(const QString &chord);
    Q_INVOKABLE void resetTalk();
    Q_INVOKABLE void commitHeyKivi(const QString &chord);
    Q_INVOKABLE void clearHeyKivi();
    Q_INVOKABLE void commitPasteLast(const QString &chord);
    Q_INVOKABLE void clearPasteLast();
    Q_INVOKABLE void setPasteLastError(const QString &error);
    Q_INVOKABLE void setEscapeCancelsTake(bool on);
    Q_INVOKABLE void resetPane();
    // Keys held in a capture field: show why they would be refused.
    Q_INVOKABLE void captureVerdict(const QString &row, const QVariantMap &verdict);

    // Used by HotkeyCaptureField.
    Q_INVOKABLE QString tokenForKey(int key, int nativeScanCode) const;
    Q_INVOKABLE QString compose(const QStringList &tokens) const;
    Q_INVOKABLE QString describe(const QString &chord) const;
    Q_INVOKABLE QVariantMap assess(const QString &chord) const;

signals:
    void changed();
    void talkBindingRequested(const QString &chord);
    void heyKiviBindingRequested(const QString &chord); // "" turns Hey Kivi off
    // An invalid value means "remove the key".
    void storeRequested(const QString &key, const QVariant &value);
    void notePrompted(const QString &row);

private:
    Kivi::HotkeyChord talk() const;
    std::optional<Kivi::HotkeyChord> heyKivi() const;
    void store(const QString &key, const QVariant &value) { emit storeRequested(key, value); }
    void storeHeyKivi(const std::optional<QString> &value);
    void bindHeyKivi() { emit heyKiviBindingRequested(heyKiviChord()); }
    bool registerPasteLast(const QString &chord, QString *error);
    void refreshNotes(const QString &kiviRefusal = {}, const QString &heyKiviRefusal = {});
    QString talkNote() const;
    QString heyNote() const;

    Kivi::HotkeyChord m_defaultTalk = Kivi::defaultTalkChord();
    Kivi::HotkeyChord m_defaultHeyKivi = Kivi::defaultHeyKiviChord();
    std::optional<QString> m_talkStored;
    std::optional<QString> m_heyStored;
    QString m_pasteLast;
    QString m_pasteError;
    QString m_movedChord;
    bool m_escapeCancelsTake = true;
    QString m_kiviNote;
    QString m_heyKiviNote;
    PasteLastRegistrar m_registrar;
};
