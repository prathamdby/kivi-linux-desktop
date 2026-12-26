#pragma once

#include "ipc/client.h"

#include <QJsonObject>
#include <QObject>
#include <QString>

#include <memory>

namespace kivi::ui {

// The text to show for a message the service sends under `errorKey`, an error
// by default. `<errorKey>Source` is the English catalog key and `<errorKey>Args`
// fill its %1.. placeholders; otherwise the raw text is shown.
QString errorText(const QJsonObject &object, const QString &errorKey = QStringLiteral("error"));

// Shared plumbing for the feature view models. A reply still on its way is
// dropped when the account signs out or this model is destroyed.
class Model : public QObject {
    Q_OBJECT

public:
    explicit Model(kivi::ipc::Client &client, QObject *parent = nullptr);

signals:
    void notice(const QString &text);

protected:
    kivi::ipc::Client *client() const { return m_client; }
    bool signedIn() const { return m_signedIn; }
    void noteSignedIn(bool signedIn);
    virtual void signedOut();
    void request(const QString &command, const QJsonObject &params = {}, Reply reply = {});
    void reportNotice(const QString &text);
    // True when a command must not be sent. `error` is the down-service sentence
    // only when the service is down. An outdated window leaves it empty.
    bool unavailable(QString &error) const;
    QJsonObject unwrapEvent(const QJsonObject &payload) const;
    QJsonObject stateFrom(const QJsonObject &payload) const;

private:
    void dropReplies();

    kivi::ipc::Client *m_client;
    std::unique_ptr<QObject> m_requests;
    bool m_signedIn = false;
};

} // namespace kivi::ui
