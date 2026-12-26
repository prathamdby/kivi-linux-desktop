#include "take/heykivi/assistant.h"

#include "store/settings_store.h"
#include "take/heykivi/listen.h"

#include <QJsonObject>

using namespace Qt::StringLiterals;

namespace kivi::take::heykivi {

Assistant::Assistant(AssistantServices services, const QString &conversationPath, QObject *parent)
    : QObject(parent), m_services(std::move(services)),
      m_controller(m_services.desktop, m_services.account, conversationPath, m_services.timings),
      m_dictation(m_services.take, m_services.desktop, m_controller) {
    connect(&m_controller, &Controller::listenRequested, this, &Assistant::startListening);
    connect(&m_controller, &Controller::listenFinished, this, &Assistant::finishListening);
    connect(&m_controller, &Controller::listenDiscarded, this, &Assistant::stopListening);
    connect(&m_controller, &Controller::resultReady, this,
            [this] { m_services.playCue(CuePlayer::Cue::Complete); });
}

Assistant::~Assistant() = default;

void Assistant::press(bool down, qint64 at) {
    if (!down) {
        m_controller.keyUp(at);
        return;
    }
    if (!m_controller.isListening()) {
        if (!takeIsFree() || m_controller.isBusy())
            return;
        readSettings();
        m_services.notices.clearError();
    }
    m_controller.keyDown(at);
}

bool Assistant::takesOver(TakeCommand command) {
    switch (command) {
    case TakeCommand::Start:
    case TakeCommand::Toggle:
    case TakeCommand::EditStart:
    case TakeCommand::EditToggle:
        if (m_controller.isListening()) {
            m_controller.keyDown();
            return true;
        }
        return m_controller.isBusy();
    case TakeCommand::Cancel:
    case TakeCommand::EditCancel:
        m_controller.cancel();
        return false;
    default:
        return false;
    }
}

void Assistant::accountChanged() {
    const std::optional<AccountScope> now = m_services.account.scope();
    if (now == m_owner)
        return;
    m_owner = now;
    if (now)
        m_controller.accountSwitched();
    else
        m_controller.forget();
}

bool Assistant::takeIsFree() {
    const TakeSnapshot take = m_services.take.snapshot();
    if ((take.phase.isEmpty() || take.phase == "idle"_L1) && !take.retrying)
        return true;
    m_services.notices.error({QT_TRANSLATE_NOOP("Kivi", "finish dictating first")});
    return false;
}

// Read as an action starts, so that changing a setting midway does not change what it keeps.
void Assistant::readSettings() {
    m_controller.setScreenContext(m_services.settings.current().screenContext);
    m_controller.setIncognito(m_services.settings.current().incognito);
}

void Assistant::startListening() {
    const Settings &settings = m_services.settings.current();
    SessionConfig config;
    config.languageHint = settings.languageHint;
    config.inputDevice = settings.inputDevice;
    config.incognito = settings.incognito;
    config.formatting = false;
    config.idleTimeoutSecs = settings.idleTimeoutSecs;
    m_listen = std::make_unique<Listen>(m_services.desktop, m_services.account, m_services.makeSession, config);
    connect(m_listen.get(), &Listen::heard, this, [this](const QString &instruction) {
        stopListening();
        m_controller.instruction(instruction);
    });
    connect(m_listen.get(), &Listen::failed, this, [this](const Message &why) {
        stopListening();
        m_services.notices.error(why);
        m_controller.cancel();
    });
    m_services.playCue(CuePlayer::Cue::Start);
    m_services.setDictating(true);
}

void Assistant::finishListening() {
    if (!m_listen)
        return;
    m_services.playCue(CuePlayer::Cue::Stop);
    m_services.setDictating(false);
    m_listen->finish();
}

// The session may be the one calling.
void Assistant::stopListening() {
    if (!m_listen)
        return;
    m_listen->disconnect(this);
    m_listen.release()->deleteLater();
    m_services.setDictating(false);
}

QJsonObject Assistant::payload() const {
    QJsonObject payload = QJsonObject::fromVariantMap(m_controller.box());
    payload.insert(u"hint"_s, m_controller.hint());
    payload.insert(u"listening"_s, m_controller.isListening());
    return payload;
}

void Assistant::registerCommands(Commands &commands) {
    commands.topic(u"hey_kivi"_s, [this] { return payload(); });
    const auto publish = [&commands] { commands.publish(u"hey_kivi"_s); };
    connect(&m_controller, &Controller::changed, this, publish);
    connect(&m_controller, &Controller::hintChanged, this, publish);

    const auto on = [&commands](const QString &name, std::function<void(const QJsonObject &)> run) {
        commands.command(name, [run = std::move(run)](const QJsonObject &request, const ::Reply &reply) {
            run(request);
            reply(true, {}, {});
        });
    };
    on(u"hey_kivi_answer"_s, [this](const QJsonObject &request) {
        if (!takeIsFree())
            return;
        readSettings();
        m_controller.answer(request.value(u"text"_s).toString());
    });
    on(u"hey_kivi_follow_up"_s, [this](const QJsonObject &) {
        if (!takeIsFree() || m_controller.isBusy())
            return;
        readSettings();
        m_controller.followUp();
    });
    on(u"hey_kivi_edit"_s, [this](const QJsonObject &request) {
        if (!takeIsFree())
            return;
        readSettings();
        m_controller.askToEdit(request.value(u"instruction"_s).toString());
    });
    on(u"hey_kivi_commit"_s, [this](const QJsonObject &request) {
        readSettings();
        m_controller.editText(request.value(u"text"_s).toString());
    });
    on(u"hey_kivi_copy"_s,
       [this](const QJsonObject &request) { m_controller.copy(request.value(u"text"_s).toString()); });
    on(u"hey_kivi_copy_original"_s, [this](const QJsonObject &) { m_controller.copyOriginal(); });
    on(u"hey_kivi_undo"_s, [this](const QJsonObject &) { m_controller.undo(); });
    on(u"hey_kivi_cancel"_s, [this](const QJsonObject &) { m_controller.cancel(); });
    on(u"hey_kivi_open"_s, [this](const QJsonObject &) { m_controller.openBox(); });
    on(u"hey_kivi_close"_s, [this](const QJsonObject &) { m_controller.closeBox(); });
    on(u"hey_kivi_select"_s,
       [this](const QJsonObject &request) { m_controller.selectEvent(request.value(u"event"_s).toInt()); });
    on(u"hey_kivi_expand"_s, [this](const QJsonObject &) { m_controller.toggleExpanded(); });
    on(u"hey_kivi_hover"_s,
       [this](const QJsonObject &request) { m_controller.setHovered(request.value(u"hovered"_s).toBool()); });
}

} // namespace kivi::take::heykivi
