#pragma once

// What the modules know of each other (architecture.md 3.2).

#include "core/screen.h"
#include "core/types.h"

#include <QCoreApplication>
#include <QObject>
#include <QSet>

// desktop/. Callbacks are posted to the caller's event loop, never run inside the
// call, and dropped if `context` is destroyed. Requests run one at a time in the
// order made.
class DesktopPort {
public:
    virtual ~DesktopPort() = default;
    virtual void focusedWindow(QObject *context, std::function<void(std::optional<FocusedWindow>)>) = 0;
    virtual void selection(const std::optional<FocusedWindow> &, QObject *context,
                           std::function<void(Selection)>) = 0;
    virtual void screenContext(const std::optional<FocusedWindow> &, int budgetMs, QObject *context,
                               std::function<void(Kivi::ScreenContext)>) = 0;
    virtual void sensitivity(const std::optional<FocusedWindow> &, int budgetMs, QObject *context,
                             std::function<void(Kivi::SensitiveFocus)>) = 0;
    virtual void deliver(const Delivery &, std::function<void(DeliveryResult)>) = 0; // always runs
    virtual void copy(const QString &, std::function<void(bool ok)>) = 0;
    virtual bool wroteToClipboard(const QString &) const = 0; // keeps Kivi's own writes out of history
    // Starts or keeps watching. `copied` gets each copy this desktop hears of
    // itself, or why watching stopped, after which it is off. Where a helper
    // runs `kivi --clipboard-capture`, only failures arrive here.
    virtual void watchClipboard(bool on, QObject *context,
                                std::function<void(QString text, Message failure)> copied) = 0;
    virtual bool isTerminal(const FocusedWindow &) const = 0;
    virtual bool isSensitive(const FocusedWindow &) const = 0;
    virtual bool isKivi(const FocusedWindow &) const = 0; // Kivi's own window

    // Hey Kivi. A desktop that cannot do these says it did not answer.
    virtual void focusedField(const std::optional<FocusedWindow> &, QObject *context,
                              std::function<void(FieldState)> done) {
        later(context, [done] { done(FieldState{}); });
    }
    virtual void selectText(const std::optional<FocusedWindow> &, const QString &fieldId, int start, int length,
                            QObject *context, std::function<void(bool ok)> done) {
        Q_UNUSED(fieldId)
        Q_UNUSED(start)
        Q_UNUSED(length)
        later(context, [done] { done(false); });
    }
    virtual void copyProbe(const FocusedWindow &, QObject *context, std::function<void(CopyProbe)> done) {
        later(context, [done] { done(CopyProbe{}); });
    }

    // What this desktop binds when the settings name no chord.
    virtual Shortcuts defaultShortcuts() const { return {}; }
    virtual void bindShortcuts(const Shortcuts &) {} // replaces what was bound before
    // What is bound; `changed` runs now and after every change.
    virtual void shortcuts(QObject *context, std::function<void(QList<BoundShortcut>)> changed) {
        later(context, [changed] { changed({}); });
    }
    // Escape as a shortcut in every app, only for as long as it is wanted.
    virtual bool canGrabEscape() const { return false; }
    virtual void grabEscape(bool on) { Q_UNUSED(on) }

    // Shortcuts the desktop layer grabs. `pressed` runs for each change until
    // `context` is destroyed; where the compositor runs `kivi`, never.
    virtual void watchHotkeys(QObject *context, std::function<void(HotkeyEvent)> pressed) {
        Q_UNUSED(context)
        Q_UNUSED(pressed)
    }
    // The Settings status lines; `changed` runs now and after every change.
    virtual void status(QObject *context, std::function<void(QList<DesktopStatus>)> changed) {
        later(context, [changed] { changed({}); });
    }
    virtual void requestAccess() {} // asks again after a refused permission dialog

private:
    static void later(QObject *context, std::function<void()> run) {
        QMetaObject::invokeMethod(context, std::move(run), Qt::QueuedConnection);
    }
};

// account/, as take/ and service/ call it.
class AccountPort {
public:
    virtual ~AccountPort() = default;
    virtual std::optional<AccountScope> scope() const = 0; // empty when signed out
    virtual void bearer(QObject *context, BearerCallback) = 0;
    virtual void refreshBearer(QObject *context, BearerCallback) = 0;
    virtual void get(const QString &path, QObject *context, ApiCallback) = 0;
    virtual void post(const QString &path, const QJsonObject &body, QObject *context, ApiCallback) = 0;
    virtual void usageChanged() = 0;
};

enum class TakeCommand { Start, Stop, Toggle, Cancel, EditStart, EditStop, EditToggle, EditCancel, Retry, RetryAll };

struct TakeSnapshot {
    QString phase, partial, lastText, lastRaw, outputWarning, lastTakeStatus, lastTakeId;
    bool lastTakeRetryable = false, retrying = false;
};

// take/, as service/ and account/ call it.
class TakePort : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    // Replies exactly once, usually before returning; an edit, and whatever waits
    // behind it, replies once the selection has been read. The service replies to
    // an accepted command with the status, so `result` is left empty.
    virtual void command(TakeCommand, const QString &takeId, Reply) = 0;
    // The history rows the user can retry now.
    virtual QSet<QString> retryableTakes() const = 0;
    // The stores have already changed when these five are called.
    virtual void takeDeleted(const QString &takeId) = 0;
    virtual void historyCleared() = 0;
    virtual void accountDataDeleted(const DeletionPurge &) = 0;
    virtual void recordingsDiscarded() = 0; // audio retention was turned off
    virtual void scopeChanged() = 0;        // AccountPort::scope() is not what it was
    virtual void signedOut() = 0;
    virtual TakeSnapshot snapshot() const = 0;

signals:
    void changed(); // snapshot() differs
    void level(double value);
    void historyChanged();
};

// The one shared `error` field of the status JSON; service/ owns it.
class Notices {
public:
    virtual ~Notices() = default;
    virtual void error(const Message &) = 0;
    virtual void clearError() = 0; // the caller publishes the state afterwards
};

// Where a module adds its commands and the events it publishes; ipc/ implements it.
class Commands {
public:
    virtual ~Commands() = default;
    virtual void command(const QString &name, Handler) = 0;
    virtual void topic(const QString &name, std::function<QJsonObject()> payload) = 0;
    virtual void publish(const QString &topic) = 0; // sends the topic's payload to every window
    virtual QJsonObject status() const = 0;        // the `status` result, which sign-in commands reply with
};

struct SignInState {
    bool signedIn = false;
    QString email, name, pendingEmail;
    bool otpSent = false, busy = false, oauthPending = false;
};

// account/, as service/ drives it. The service builds it, gives it the take,
// lets it register, and calls start() once it owns the socket.
class AccountModule : public QObject, public AccountPort {
    Q_OBJECT

public:
    using QObject::QObject;
    virtual void setTake(TakePort &) = 0;
    // Sign-in, privacy, styles, memory, shortcuts and usage, with their topics.
    virtual void registerCommands(Commands &) = 0;
    virtual void start() = 0;
    virtual SignInState signInState() const = 0;

signals:
    void signInStateChanged();
    void scopeChanged(); // before anything is read or written for the new scope
    void historyChanged();
};
