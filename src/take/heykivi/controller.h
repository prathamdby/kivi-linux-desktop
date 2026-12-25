#pragma once

#include "core/ports.h"
#include "core/timings.h"
#include "take/heykivi/conversation.h"
#include "take/heykivi/presentation.h"
#include "take/heykivi/rules.h"
#include "take/heykivi/store.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <functional>

namespace kivi::take::heykivi {

struct Waits {
    int holdToSubmit = 420;
    int editHint = 500;
    int editorWarmup = 200;
    int ready = 4000;
    int request = 20000;
    int undoLinger = 5000;
    QList<int> readBack{120, 100, 200, 300};
    QList<int> readBackUndo{80, 160, 280, 480, 800};
    int selectionSpent = 1000;
};

class Controller : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap box READ box NOTIFY changed)
    Q_PROPERTY(QString hint READ hint NOTIFY hintChanged)

public:
    Controller(DesktopPort &desktop, AccountPort &account, const QString &storePath, const QByteArray &storeKey,
               const Waits &waits = {}, QObject *parent = nullptr);

    QVariantMap box() const;
    QString hint() const { return m_hint; }
    bool isListening() const { return m_phase == Phase::Listening; }
    bool isBusy() const { return m_phase != Phase::Idle || m_writing; }

    void setScreenContext(bool on) { m_screenContext = on; }
    void setIncognito(bool on) { m_incognito = on; }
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
    void setHovered(bool hovered) { m_hovered = hovered; }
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
    enum class Phase { Idle, Listening, Transcribing, Requesting };

    struct Target {
        QString kind, label, text, revisesTurnId;
        std::optional<FocusedWindow> window;
        QString fieldId;
        bool fromCopy = false;
        bool secure = false;
        bool unreadSelection = false;
        std::optional<bool> editable, canReplace;
        std::optional<Keep> refuseRewrite;
        std::optional<int> restoreCaret;
        bool answering = false;
        QString openingRaw, openingPasted;
        bool openingShown = false;
        QJsonObject screen;
    };

    struct Spent {
        QString windowId, fieldId, text;
        QElapsedTimer since;
    };

    struct Change {
        std::optional<FocusedWindow> window;
        QString fieldId, before, after, inserted;
        UndoPlan plan;
    };

    void resolveTarget(bool answering, std::function<void(Target)> done);
    void inspectField(Target target, const FocusedWindow &window, std::function<void(Target)> done);
    void takeField(Target target, const FieldState &field, std::function<void(Target)> done);
    bool isSpent(const Target &target, const FieldState &field) const;
    void probeCopy(Target target, const FieldState &field, bool retry, std::function<void(Target)> done);
    void takeSelection(Target target, const FieldState &field, const QString &selection, bool fromCopy,
                       std::function<void(Target)> done);
    void tryLastDictation(Target target, const FieldState &field, std::function<void(Target)> done);
    void writingHere(Target target, const FieldState &field, std::function<void(Target)> done);
    void refuseTarget(Target target, const FieldState &field, Keep keep, std::function<void(Target)> done);
    void finishTarget(Target target, const FieldState &field, std::function<void(Target)> done);

    void send(const QString &instruction, const QString &input);
    void readScreen(const QString &instruction);
    void post(const QString &instruction);
    void fail(const QString &message);
    void apply(const Applied &applied);

    void replaceTarget(const Applied &applied);
    void writeNew(const Applied &applied);
    void keep(const QString &turnId, Keep keep, const QString &banner = QString());
    void deliver(const QString &turnId, const FocusedWindow &window, const QString &text,
                 const std::optional<QString> &before, bool replacing);
    void readBack(const QList<int> &delays, const FocusedWindow &window,
                  std::function<bool(const FieldState &)> matches, std::function<void(bool, const FieldState &)> done);
    void releaseSelection();
    void placed(const QString &turnId, Keep keep);
    void finishUndo(UndoOffer::State state, const QString &reason = QString());

    void setHint(const QString &hint);
    void persist();
    QString owner() const;
    int selected() const;
    const Turn *selectedTurn() const;
    QString shownText() const;
    void startListening();
    void finishListening();
    void targetResolved(const Target &target);
    void retarget(std::function<void()> then);

    DesktopPort &m_desktop;
    AccountPort &m_account;
    ConversationStore m_store;
    Waits m_waits;
    LastDictations m_dictations;
    Spent m_spent;

    Conversation m_conversation;
    bool m_closed = false;
    bool m_restored = false;
    bool m_screenContext = false;
    bool m_incognito = false;
    QString m_answerKey;

    Phase m_phase = Phase::Idle;
    quint64 m_generation = 0;
    quint64 m_signOuts = 0;
    bool m_writing = false;
    bool m_latched = false;
    QElapsedTimer m_held;
    bool m_resolved = false;
    Target m_target;
    QString m_waiting, m_waitingInput;
    QString m_requestInput;
    QTimer m_requestTimeout;

    bool m_open = false;
    bool m_expanded = false;
    bool m_hovered = false;
    int m_selected = -1;
    QString m_error, m_banner, m_hint, m_text;
    std::optional<Change> m_change;
    UndoOffer m_undo;
    QTimer m_undoLinger;
};

} // namespace kivi::take::heykivi
