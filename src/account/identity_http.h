#pragma once

#include "core/ports.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QPair>
#include <functional>

namespace kivi::account {

struct IdentityResponse {
    bool ok = false;
    int status = 0;
    QJsonObject json;
    QByteArray raw;
    Message error;
};

// Requests to Sarvam's account services and the sign-in landing page. They go
// out as the official client's do.
class IdentityHttp : public QObject {
public:
    using Headers = QList<QPair<QByteArray, QByteArray>>;
    using Callback = std::function<void(const IdentityResponse &)>;

    using QObject::QObject;

    // Dropped, and the request aborted, if `context` is destroyed first.
    void send(const QByteArray &method, const QString &url, const QByteArray &body, const Headers &headers,
              int timeoutMs, QObject *context, Callback callback);

private:
    QNetworkAccessManager m_network;
};

} // namespace kivi::account
