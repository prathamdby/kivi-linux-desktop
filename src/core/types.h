#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

struct DeletionPurge {
    QString owner;
    QString id;
    QDateTime beforeUtc;
    QString orgId;
    QString workspaceId;
    bool accountWide = false;
};

struct AccountScope {
    QString userId, orgId, workspaceId;
    bool operator==(const AccountScope &other) const {
        return userId == other.userId && orgId == other.orgId && workspaceId == other.workspaceId;
    }
};

// Text the service shows to a person.
struct Message {
    const char *source = nullptr; // English text and catalog key, marked with QT_TRANSLATE_NOOP
    QStringList args;
    QString raw; // server text, shown as is

    static Message text(const QString &shown) { return Message{nullptr, {}, shown}; }
    bool isEmpty() const { return !source && raw.isEmpty(); }
    QString english() const {
        if (!source)
            return raw;
        QString out = QString::fromUtf8(source);
        for (const QString &arg : args)
            out = out.arg(arg);
        return out;
    }
};

using Reply = std::function<void(bool ok, const QJsonObject &result, const Message &error)>;
// One command: the request as received, and where its reply goes.
using Handler = std::function<void(const QJsonObject &request, Reply reply)>;
using AddCommand = std::function<void(const QString &command, Handler handler)>;

using BearerCallback = std::function<void(bool ok, const QString &bearer, const QString &error)>;
using ApiCallback = std::function<void(bool ok, int status, const QJsonObject &json, const QString &error)>;

struct FocusedWindow {
    QString appId, title, id;
    qint64 pid = 0;
};

struct Selection {
    bool sensitive = false;
    QString text;
};

struct Delivery {
    QString text;
    std::optional<FocusedWindow> target; // window the take started in
    bool targetIsKivi = false;           // then copy only
    bool autoPaste = true;
    bool pressReturn = false;       // voice send
    bool requireSameWindow = false; // voice send
    bool allowTerminalReturn = false;
    bool allowUnverifiedFocus = false;
};

struct DeliveryResult {
    bool ok = false;
    bool submitted = false;
    Message error;
};
