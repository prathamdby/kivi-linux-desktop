#pragma once

#include "core/hotkey_chords.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>

#include <optional>

namespace kivi::ui {

// The Shortcuts pane. It owns no storage and binds no keys: it asks for both through signals.
class HotkeySettings : public QObject {
    Q_OBJECT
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
    explicit HotkeySettings(QObject *parent = nullptr);

    void setDefaults(const kivi::core::HotkeyChord &talk, const kivi::core::HotkeyChord &hey);

    QString talkChord() const;
    QString heyKiviChord() const;
    QString pasteLastChord() const { return m_pasteLast; }
    bool escapeCancelsTake() const { return m_escapeCancelsTake; }
    QString kiviNote() const { return m_kiviNote; }
    QString heyKiviNote() const { return m_heyKiviNote; }
    QString pasteLastMessage() const { return m_pasteError; }
    QString resetTooltip() const;
    QString doubleTapKeycap() const;
    QString escapeCaption() const;

    Q_INVOKABLE void load(const QVariantMap &stored);
    Q_INVOKABLE QString takeMovedNotice();
    Q_INVOKABLE void commitTalk(const QString &chord);
    Q_INVOKABLE void resetTalk();
    Q_INVOKABLE void commitHeyKivi(const QString &chord);
    Q_INVOKABLE void clearHeyKivi();
    Q_INVOKABLE void commitPasteLast(const QString &chord);
    Q_INVOKABLE void clearPasteLast();
    // The binder refused. An empty error gets the general sentence.
    Q_INVOKABLE void setPasteLastError(const QString &error);
    Q_INVOKABLE void setEscapeCancelsTake(bool on);
    Q_INVOKABLE void resetPane();
    Q_INVOKABLE QString tokenForKey(int key, int nativeScanCode) const;
    Q_INVOKABLE QString compose(const QStringList &tokens) const;
    Q_INVOKABLE QString describe(const QString &chord) const;
    Q_INVOKABLE QVariantMap assess(const QString &chord) const;

signals:
    void changed();
    void talkBindingRequested(const QString &chord);
    void heyKiviBindingRequested(const QString &chord);
    void pasteLastBindingRequested(const QString &chord);
    void storeRequested(const QString &key, const QVariant &value);

private:
    void refreshNotes();

    kivi::core::HotkeyChord m_defaultTalk;
    kivi::core::HotkeyChord m_defaultHey;
    std::optional<QString> m_talkStored;
    std::optional<QString> m_heyStored;
    QString m_pasteLast;
    QString m_pasteError;
    QString m_moved;
    bool m_escapeCancelsTake = true;
    QString m_kiviNote;
    QString m_heyKiviNote;
};

} // namespace kivi::ui
