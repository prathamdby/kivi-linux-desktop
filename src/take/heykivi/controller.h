#pragma once

#include "core/ports.h"
#include "core/timings.h"
#include "take/heykivi/box.h"
#include "take/heykivi/exchange.h"
#include "take/heykivi/kept_conversation.h"
#include "take/heykivi/recent.h"
#include "take/heykivi/target.h"
#include "take/heykivi/undo.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <optional>

namespace kivi::take::heykivi {

struct Written;
class TargetSearch;

// One Hey Kivi exchange at a time, from the key to the answer box.
class Controller : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap box READ box NOTIFY changed)
    Q_PROPERTY(QString hint READ hint NOTIFY hintChanged)

public:
    Controller(DesktopPort &desktop, AccountPort &account, const QString &storePath, const QByteArray &storeKey,
               const Kivi::Timings &timings = Kivi::kTimings, QObject *parent = nullptr);
    ~Controller() override;

    QVariantMap box() const;
    QString hint() const { return m_hint; }
    bool isListening() const { return m_stage == Stage::Listening || m_stage == Stage::Latched; }
    bool isBusy() const { return m_stage != Stage::Idle || m_undo.running(); }

    void setScreenContext(bool on) { m_screenContext = on; }
    void setIncognito(bool on) { m_kept.setIncognito(on); }
    void setAnswerKey(const QString &key);

    void keyDown();
    void keyUp();
    void instruction(const QString &text);
    void cancel();

    void restore();
    void forget();
    void dictationStarted();
    void dictationHeard();
    void dictationDelivered(const FocusedWindow &window, const QString &raw, const QString &pasted);

    void openBox();
    void closeBox();
    void showKeptText(const QString &text, const QString &banner);
    void setHovered(bool hovered) { m_view.hovered = hovered; }
    void toggleExpanded();
    void selectEvent(int event);
    void followUp();
    void answer(const QString &text);
    void editText(const QString &text);
    void askToEdit(const QString &instruction);
    void copy(const QString &text);
    void undo();
    void copyOriginal();

signals:
    void listenRequested();
    void listenFinished();
    void listenDiscarded();
    void changed();
    void hintChanged();

private:
    enum class Stage {
        Idle,
        Listening, // the key is held
        Latched,   // tapped, and listening until the next tap
        Transcribing,
        Requesting,
        Writing
    };

    void startListening();
    void finishListening();
    void search(bool answering, std::function<void(Target)> done);
    void retarget(std::function<void()> then); // looks again if Kivi asked which text
    void targetResolved(Target target);

    void send(const Instruction &instruction);
    void answered(Answered answered);
    void fail(Failure failure);
    void apply(const Applied &applied);
    void write(const Applied &applied, bool replacing);
    void written(const QString &turnId, const Written &written);
    void keep(const QString &turnId, Keep keep, const QString &banner = QString());
    void placed(const QString &turnId, Keep keep);
    void setHint(const QString &hint);

    DesktopPort &m_desktop;
    AccountPort &m_account;
    const Kivi::Timings m_timings;
    Recent m_recent;
    KeptConversation m_kept;
    BoxView m_view;
    Undo m_undo;

    Stage m_stage = Stage::Idle;
    Target m_target;
    std::unique_ptr<TargetSearch> m_search; // still looking for the target
    std::unique_ptr<QObject> m_job;         // the request or the write in flight
    std::optional<Instruction> m_waiting;   // heard before the target was found

    QElapsedTimer m_press;
    QTimer m_editHint, m_boxLinger;
    QString m_hint, m_answerKey;
    bool m_screenContext = false;
};

} // namespace kivi::take::heykivi
