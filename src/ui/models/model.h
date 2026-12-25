#pragma once

#include "ipc/client.h"

#include <QJsonObject>
#include <QObject>
#include <QString>

namespace kivi::ui {

// The text to show for an event or reply error. `errorSource` is the English
// catalog key and `errorArgs` fill its %1.. placeholders; otherwise the raw
// error text is shown.
QString errorText(const QJsonObject &object, const QString &errorKey = QStringLiteral("error"));

// Shared plumbing for the feature view models: send a command and let the
// reply land on this object's event loop.
class Model : public QObject {
    Q_OBJECT

public:
    explicit Model(kivi::ipc::Client &client, QObject *parent = nullptr);

signals:
    void notice(const QString &text);

protected:
    kivi::ipc::Client *client() const { return m_client; }
    bool signedIn() const { return m_signedIn; }
    void request(const QString &command, const QJsonObject &params = {}, Reply reply = {});
    void reportNotice(const QString &text);
    // True when a command must not be sent. `error` is the down-service sentence
    // only when the service is down. An outdated window leaves it empty.
    bool unavailable(QString &error) const;
    QJsonObject unwrapEvent(const QJsonObject &payload) const;
    QJsonObject stateFrom(const QJsonObject &payload) const;

private:
    kivi::ipc::Client *m_client;
    bool m_signedIn = false;
};

} // namespace kivi::ui
