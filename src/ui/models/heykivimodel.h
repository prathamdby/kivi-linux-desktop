#pragma once

#include "ui/models/model.h"

#include <QVariantMap>

namespace kivi::ui {

// What the answer box draws, as the service publishes it, and what the person asks of it.
class HeyKiviModel : public Model {
    Q_OBJECT
    Q_PROPERTY(QVariantMap box READ box NOTIFY boxChanged)
    Q_PROPERTY(QString hint READ hint NOTIFY statusChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY statusChanged)

public:
    explicit HeyKiviModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantMap box() const { return m_box; }
    QString hint() const { return m_hint; }
    bool listening() const { return m_listening; }

    Q_INVOKABLE void open();
    Q_INVOKABLE void close();
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE void copyOriginal();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void followUp();
    Q_INVOKABLE void answer(const QString &text);
    Q_INVOKABLE void commitText(const QString &text);
    Q_INVOKABLE void edit(const QString &instruction);
    Q_INVOKABLE void select(int event);
    Q_INVOKABLE void toggleExpanded();
    Q_INVOKABLE void setHovered(bool hovered);

signals:
    void boxChanged();
    void statusChanged();

private:
    void apply(QJsonObject published);
    void send(const QString &command, const QJsonObject &params = {});

    QVariantMap m_box;
    QString m_hint;
    bool m_listening = false;
};

} // namespace kivi::ui
