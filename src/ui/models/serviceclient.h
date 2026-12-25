#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>

namespace kivi::ui {

// What the window's view models need from the service connection. The app
// wires it to ipc::Client; tests substitute a fake.
class ServiceClient : public QObject {
    Q_OBJECT

public:
    using Reply = std::function<void(bool ok, const QJsonObject &result, const QString &error)>;

    explicit ServiceClient(QObject *parent = nullptr) : QObject(parent) {}
    ~ServiceClient() override = default;

    virtual bool connected() const = 0;
    virtual bool serviceFailed() const = 0;
    virtual bool outdated() const = 0;
    virtual void request(const QString &command, const QJsonObject &params, QObject *context, Reply reply) = 0;

signals:
    void event(const QString &topic, const QJsonObject &payload);
    void connectionChanged();
};

} // namespace kivi::ui
