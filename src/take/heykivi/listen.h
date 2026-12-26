#pragma once

#include "core/ports.h"
#include "take/session.h"

#include <QObject>

#include <memory>

namespace kivi::take::heykivi {

// One spoken instruction, from now until finish(). It ends with one heard() or one failed(); destroying it
// first drops the audio.
class Listen : public QObject {
    Q_OBJECT

public:
    Listen(DesktopPort &desktop, AccountPort &account, SessionFactory makeSession, SessionConfig config,
           QObject *parent = nullptr);
    ~Listen() override;

    void finish(); // the person has stopped speaking

signals:
    void heard(const QString &instruction);
    void failed(const Message &why);

private:
    void authorize();
    void open();
    void close(const QString &reason);

    AccountPort &m_account;
    const SessionFactory m_makeSession;
    SessionConfig m_config;
    std::unique_ptr<QObject> m_waiting = std::make_unique<QObject>();
    std::unique_ptr<Session> m_session;
};

} // namespace kivi::take::heykivi
