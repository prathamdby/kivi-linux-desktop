#pragma once

#include "core/ports.h"
#include "core/timings.h"
#include "take/heykivi/conversation.h"
#include "take/heykivi/target.h"

#include <QObject>

#include <functional>
#include <memory>
#include <optional>

namespace kivi::take::heykivi {

enum class Input { Voice, Typed };

struct Instruction {
    QString text;
    Input input = Input::Voice;
};

enum class Failure { Network, Refused, TooSlow, ConversationFull };

struct Answered {
    std::optional<Failure> failure;
    std::optional<Applied> applied;
    Target target; // as it was sent
};

// One instruction sent to Kivi and its answer. Destroying it forgets both.
class Exchange : public QObject {
    Q_OBJECT

public:
    Exchange(DesktopPort &desktop, AccountPort &account, const Kivi::Timings &timings, const Target &target,
             QObject *parent);

    void send(const Instruction &instruction, const Conversation &from, bool screenContext,
              std::function<void(Answered)> done);

private:
    void checkReady();
    void readScreen();
    void post();
    void fail(Failure failure);
    void finish(Answered answered);

    DesktopPort &m_desktop;
    AccountPort &m_account;
    const Kivi::Timings &m_timings;
    Target m_target;
    Instruction m_instruction;
    Conversation m_from;
    bool m_screenContext = false;
    std::function<void(Answered)> m_done;
    std::unique_ptr<QObject> m_readiness;
};

// A change asked for to the text in the answer box.
class TextEditCall : public QObject {
    Q_OBJECT

public:
    TextEditCall(AccountPort &account, const Kivi::Timings &timings, QObject *parent);

    // `done` gets nothing when the edit did not work out.
    void send(const QString &text, const QString &instruction,
              std::function<void(std::optional<QString>)> done);

private:
    void finish(const std::optional<QString> &edited);

    AccountPort &m_account;
    const Kivi::Timings &m_timings;
    std::function<void(std::optional<QString>)> m_done;
};

} // namespace kivi::take::heykivi
