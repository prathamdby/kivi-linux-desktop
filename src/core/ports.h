#pragma once

#include "core/screen.h"
#include "core/types.h"

#include <QObject>

// Callbacks are posted to the caller's event loop, never run inside the call, and
// dropped if `context` is destroyed. Requests run one at a time in the order made.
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
    virtual void watchClipboard(bool on) = 0;
    virtual Message clipboardWatchError() const = 0; // why it is not watching, when it should be
    virtual void onClipboardWatchError(QObject *context, std::function<void()> changed) = 0;
    virtual bool isTerminal(const FocusedWindow &) const = 0;
    virtual bool isSensitive(const FocusedWindow &) const = 0;
};

class AccountPort {
public:
    virtual ~AccountPort() = default;
    virtual std::optional<AccountScope> scope() const = 0; // empty when signed out
    virtual void bearer(QObject *context, BearerCallback) = 0;
    virtual void refreshBearer(QObject *context, BearerCallback) = 0;
    virtual void post(const QString &path, const QJsonObject &body, QObject *context, ApiCallback) = 0;
    virtual void usageChanged() = 0;
};

enum class TakeCommand { Start, Stop, Toggle, Cancel, EditStart, EditStop, EditToggle, EditCancel, Retry, RetryAll };

struct TakeSnapshot {
    QString phase, partial, lastText, lastRaw, outputWarning, lastTakeStatus, lastTakeId;
    bool lastTakeRetryable = false, retrying = false;
};

class TakePort {
public:
    virtual ~TakePort() = default;
    virtual void command(TakeCommand, const QString &takeId, Reply) = 0;
    virtual void takeDeleted(const QString &takeId) = 0;
    virtual void historyCleared() = 0;
    virtual void accountDataDeleted(const DeletionPurge &) = 0;
    virtual void scopeChanged() = 0;
    virtual void signedOut() = 0;
    virtual TakeSnapshot snapshot() const = 0;
};

// The one shared `error` field of the status JSON.
class Notices {
public:
    virtual ~Notices() = default;
    virtual void error(const Message &) = 0;
    virtual void clearError() = 0;
};
