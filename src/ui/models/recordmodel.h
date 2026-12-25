#pragma once

#include "ui/models/model.h"

#include <QString>

namespace kivi::ui {

class RecordModel : public Model {
    Q_OBJECT
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(QString partialText READ partialText NOTIFY changed)
    Q_PROPERTY(QString lastText READ lastText NOTIFY changed)
    Q_PROPERTY(QString lastRaw READ lastRaw NOTIFY changed)
    Q_PROPERTY(QString outputWarning READ outputWarning NOTIFY changed)
    Q_PROPERTY(QString lastTakeStatus READ lastTakeStatus NOTIFY changed)
    Q_PROPERTY(bool lastTakeRetryable READ lastTakeRetryable NOTIFY changed)
    Q_PROPERTY(QString lastTakeId READ lastTakeId NOTIFY changed)
    Q_PROPERTY(bool retrying READ retrying NOTIFY changed)
    Q_PROPERTY(double micLevel READ micLevel NOTIFY micLevelChanged)

public:
    explicit RecordModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QString phase() const { return m_phase; }
    QString partialText() const { return m_partialText; }
    QString lastText() const { return m_lastText; }
    QString lastRaw() const { return m_lastRaw; }
    QString outputWarning() const { return m_outputWarning; }
    QString lastTakeStatus() const { return m_lastTakeStatus; }
    bool lastTakeRetryable() const { return m_lastTakeRetryable; }
    QString lastTakeId() const { return m_lastTakeId; }
    bool retrying() const { return m_retrying; }
    double micLevel() const { return m_micLevel; }

    Q_INVOKABLE void startDictation();
    Q_INVOKABLE void stopDictation();
    Q_INVOKABLE void cancelDictation();

signals:
    void changed();
    void micLevelChanged();

private:
    void applyState(const QJsonObject &state);
    void command(const QString &name);
    void setMicLevel(double level);

    QString m_phase = QStringLiteral("idle");
    QString m_partialText;
    QString m_lastText;
    QString m_lastRaw;
    QString m_outputWarning;
    QString m_lastTakeStatus;
    bool m_lastTakeRetryable = false;
    QString m_lastTakeId;
    bool m_retrying = false;
    double m_micLevel = 0.0;
};

} // namespace kivi::ui
