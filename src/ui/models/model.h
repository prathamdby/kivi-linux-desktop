#pragma once

#include "ui/models/serviceclient.h"

#include <QJsonObject>
#include <QObject>
#include <QString>

namespace kivi::ui {

// The text to show for an event or reply error. `errorSource` is the English
// catalog key and `errorArgs` fill its %1.. placeholders; otherwise the raw
// error text is shown.
QString errorText(const QJsonObject &object, const QString &errorKey = QStringLiteral("error"));

// Shared plumbing for the feature view models: send a command through the
// service client and let the reply land on this object's event loop.
class Model : public QObject {
    Q_OBJECT

public:
    explicit Model(ServiceClient *client, QObject *parent = nullptr);

signals:
    void notice(const QString &text);

protected:
    ServiceClient *client() const { return m_client; }
    bool signedIn() const { return m_signedIn; }
    void request(const QString &command, const QJsonObject &params = {},
                 ServiceClient::Reply reply = {});
    void reportNotice(const QString &text);
    QJsonObject unwrapEvent(const QJsonObject &payload) const;
    QJsonObject stateFrom(const QJsonObject &payload) const;

private:
    ServiceClient *m_client;
    bool m_signedIn = false;
};

} // namespace kivi::ui
