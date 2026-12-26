#include "take/heykivi/listen.h"

using namespace Qt::StringLiterals;

namespace kivi::take::heykivi {

Listen::Listen(DesktopPort &desktop, AccountPort &account, SessionFactory makeSession, SessionConfig config,
               QObject *parent)
    : QObject(parent), m_account(account), m_makeSession(std::move(makeSession)), m_config(std::move(config)) {
    desktop.focusedWindow(m_waiting.get(), [this](const std::optional<FocusedWindow> &window) {
        if (window) {
            m_config.appName = window->appId.isEmpty() ? window->title : window->appId;
            m_config.appClass = window->appId;
            m_config.windowTitle = window->title;
        }
        authorize();
    });
}

Listen::~Listen() {
    close(u"user"_s);
}

void Listen::authorize() {
    m_account.bearer(m_waiting.get(), [this](bool ok, const QString &bearer, const QString &error) {
        if (!ok) {
            m_waiting.reset();
            emit failed(Message::text(error));
            return;
        }
        m_config.bearer = bearer;
        open();
    });
}

void Listen::open() {
    m_config.refreshBearer = [&account = m_account](QObject *context, BearerCallback done) {
        account.refreshBearer(context, std::move(done));
    };
    m_session = m_makeSession(m_config);
    connect(m_session.get(), &Session::completed, this, [this](const Transcript &transcript) {
        const bool unsafe = transcript.outputSuspect || transcript.formattingDegraded;
        const QString said = transcript.raw.trimmed().isEmpty() ? transcript.formatted : transcript.raw;
        close(QString());
        if (unsafe)
            emit failed({QT_TRANSLATE_NOOP(
                "Kivi", "Kivi couldn't safely finish your edit. Nothing was pasted. Try again.")});
        else
            emit heard(said.trimmed());
    });
    connect(m_session.get(), &Session::failed, this, [this](const Failure &failure) {
        const Message why = failure.message.isEmpty() ? Message::text(failure.code) : failure.message;
        close(QString());
        emit failed(why);
    });
    m_session->start();
}

// Speech that ends before there is a session was too short to hold an instruction.
void Listen::finish() {
    if (m_session) {
        m_session->stopCapture();
        if (m_session)
            m_session->finish({});
        return;
    }
    if (!m_waiting)
        return;
    m_waiting = std::make_unique<QObject>();
    QMetaObject::invokeMethod(
        m_waiting.get(), [this] { emit heard(QString()); }, Qt::QueuedConnection);
}

// The session may be the one calling.
void Listen::close(const QString &reason) {
    m_waiting.reset();
    if (Session *session = m_session.release()) {
        session->disconnect(this);
        session->cancel(reason);
        session->deleteLater();
    }
}

} // namespace kivi::take::heykivi
