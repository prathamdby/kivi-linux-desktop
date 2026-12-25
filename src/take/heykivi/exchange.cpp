#include "take/heykivi/exchange.h"

#include "core/timings.h"
#include "take/heykivi/rules.h"

#include <QTimer>

#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::take::heykivi {

namespace {

QString wireName(TargetKind kind) {
    switch (kind) {
    case TargetKind::None:
        return QString();
    case TargetKind::Selection:
        return u"active_host_selection"_s;
    case TargetKind::LastDictation:
        return u"last_kivi_paste"_s;
    case TargetKind::FocusedDestination:
        return u"focused_destination"_s;
    case TargetKind::AppBoundDestination:
        return u"app_bound_destination"_s;
    case TargetKind::UnsafeSurface:
        return u"unsafe_surface_fallback"_s;
    case TargetKind::ShownText:
    case TargetKind::ChangedField:
        return u"orb_text"_s;
    }
    return QString();
}

} // namespace

Exchange::Exchange(DesktopPort &desktop, AccountPort &account, const Kivi::Timings &timings, const Target &target,
                   QObject *parent)
    : QObject(parent), m_desktop(desktop), m_account(account), m_timings(timings), m_target(target) {}

void Exchange::send(const Instruction &instruction, const Conversation &from, bool screenContext,
                    std::function<void(Answered)> done) {
    m_instruction = instruction;
    m_from = from;
    m_screenContext = screenContext;
    m_done = std::move(done);
    if (!m_account.scope()) {
        fail(Failure::Refused);
        return;
    }
    QTimer::singleShot(m_timings.heyKivi.request, this, [this] { fail(Failure::TooSlow); });
    checkReady();
}

void Exchange::checkReady() {
    m_readiness = std::make_unique<QObject>();
    QTimer::singleShot(m_timings.heyKivi.ready, m_readiness.get(), [this] { fail(Failure::TooSlow); });
    m_account.get(u"ready"_s, m_readiness.get(),
                  [this](bool ok, int status, const QJsonObject &json, const auto &) {
                      m_readiness.reset(); // ends the ready deadline
                      if (!ok)
                          fail(status == 0 ? Failure::Network : Failure::Refused);
                      else if (!readySupportsHeyKivi(json))
                          fail(Failure::Refused);
                      else
                          readScreen();
                  });
}

void Exchange::readScreen() {
    if (!m_screenContext || !m_target.window || m_target.secure) {
        post();
        return;
    }
    m_desktop.screenContext(m_target.window, m_timings.desktop.screenContext, this,
                            [this](const Kivi::ScreenContext &context) {
                                const ScreenProjection projection =
                                    projectScreen(m_target.screen.value(u"focused_field"_s).toObject(),
                                                  Kivi::screenContextJson(context));
                                m_target.screen = projection.screen;
                                if (projection.drifted) {
                                    m_target.kind = TargetKind::ChangedField;
                                    m_target.editable = false;
                                    m_target.canReplace = false;
                                    m_target.refuseRewrite = Keep::TextChanged;
                                }
                                post();
                            });
}

void Exchange::post() {
    Ask ask;
    ask.instruction = m_instruction.text;
    ask.input = m_instruction.input == Input::Typed ? u"typed"_s : u"voice"_s;
    ask.text = m_target.text;
    ask.appId = wireAppId(m_target.window ? m_target.window->appId : QString());
    ask.appName = m_target.window ? appName(m_target.window->appId) : ask.appId;
    ask.targetKind = wireName(m_target.kind);
    ask.targetIsEditable = m_target.editable;
    ask.targetCanReplace = m_target.canReplace;
    ask.screen = m_target.screen;
    ask.revisesTurnId = m_target.revisesTurnId;
    ask.openingRaw = m_target.openingRaw;
    ask.openingPasted = m_target.openingPasted;
    ask.openingShown = m_target.openingShown;
    const Request request = buildRequest(m_from, ask);
    m_account.post(u"v1/edit"_s, request.body, this,
                   [this, request](bool ok, int status, const QJsonObject &json, const auto &) {
                       if (!ok) {
                           fail(status == 0 ? Failure::Network : Failure::Refused);
                           return;
                       }
                       m_account.usageChanged();
                       const auto reply = parseReply(json);
                       if (!reply) {
                           fail(Failure::Refused);
                           return;
                       }
                       Applied applied = applyReply(request, *reply);
                       if (applied.failure == "HEY_KIVI_CLARIFICATION_LIMIT"_L1)
                           fail(Failure::ConversationFull);
                       else if (!applied.failure.isEmpty())
                           fail(Failure::Refused);
                       else
                           finish({std::nullopt, std::move(applied), m_target});
                   });
}

void Exchange::fail(Failure failure) {
    finish({failure, std::nullopt, m_target});
}

void Exchange::finish(Answered answered) {
    if (!m_done)
        return;
    const auto done = std::exchange(m_done, nullptr);
    done(std::move(answered));
}

TextEditCall::TextEditCall(AccountPort &account, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_account(account), m_timings(timings) {}

void TextEditCall::send(const QString &text, const QString &instruction,
                        std::function<void(std::optional<QString>)> done) {
    m_done = std::move(done);
    QTimer::singleShot(m_timings.heyKivi.request, this, [this] { finish(std::nullopt); });
    const QJsonObject body{{u"text"_s, text},
                           {u"mode"_s, u"text_edit"_s},
                           {u"persona_slug"_s, u"global"_s},
                           {u"edit_request_text"_s, instruction},
                           {u"app_bundle_id"_s, u"kivi"_s},
                           {u"app_name"_s, u"Kivi"_s}};
    m_account.post(u"v1/edit"_s, body, this, [this](bool ok, int, const QJsonObject &json, const auto &) {
        if (ok)
            m_account.usageChanged();
        const QString edited = json.value(u"text"_s).toString();
        finish(ok && !edited.isEmpty() ? std::optional(edited) : std::nullopt);
    });
}

void TextEditCall::finish(const std::optional<QString> &edited) {
    if (!m_done)
        return;
    const auto done = std::exchange(m_done, nullptr);
    done(edited);
}

} // namespace kivi::take::heykivi
