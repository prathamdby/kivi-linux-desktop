#include "take/heykivi/controller.h"

#include <QDateTime>
#include <QPointer>

namespace kivi::take::heykivi {

namespace {

constexpr int kSelectionLimit = 20000;
constexpr int kAnswerLimit = 20000;
constexpr int kUndoFieldLimit = 40000;

QString networkMessage() {
    return Controller::tr("Connection lost. Check your internet and try again.");
}

QString refusedMessage() {
    return Controller::tr("Couldn’t complete that request. Try again.");
}

bool sameWindow(const std::optional<FocusedWindow> &a, const std::optional<FocusedWindow> &b) {
    return a && b && a->appId == b->appId && a->id == b->id && a->pid == b->pid;
}

QString appName(const QString &appId) {
    if (appId == wireAppId(QString()))
        return QString();
    QStringList words = appId.section('.', -1).split('-', Qt::SkipEmptyParts);
    for (QString &word : words)
        word[0] = word.at(0).toUpper();
    return words.join(' ');
}

QString appName(const std::optional<FocusedWindow> &window) {
    return window ? appName(window->appId) : QString();
}

bool caretKnown(const FieldState &field) {
    return field.answered && field.editable && field.caret >= 0 && field.selection.isEmpty();
}

} // namespace

Controller::Controller(DesktopPort &desktop, AccountPort &account, const QString &storePath,
                       const QByteArray &storeKey, const Waits &waits, QObject *parent)
    : QObject(parent), m_desktop(desktop), m_account(account), m_store(storePath, storeKey), m_waits(waits) {
    m_requestTimeout.setSingleShot(true);
    connect(&m_requestTimeout, &QTimer::timeout, this, [this] {
        ++m_generation;
        if (m_requestInput != QLatin1String("box")) {
            fail(tr("Kivi took too long. Try again."));
            return;
        }
        m_phase = Phase::Idle;
        m_banner = tr("edit failed — try again");
        emit changed();
    });
    m_undoLinger.setSingleShot(true);
    connect(&m_undoLinger, &QTimer::timeout, this, [this] {
        if (m_hovered)
            m_undoLinger.start(m_waits.undoLinger);
        else
            closeBox();
    });
}

void Controller::setAnswerKey(const QString &key) {
    m_answerKey = key;
    emit changed();
}

void Controller::keyDown() {
    if (m_writing || m_phase == Phase::Requesting || m_phase == Phase::Transcribing)
        return;
    if (m_phase == Phase::Listening) {
        finishListening();
        return;
    }
    startListening();
    if (m_conversation.pendingTurn() && !m_closed) {
        setHint(tr("answer kivi"));
        retarget([] {});
    } else {
        resolveTarget(false, [this](const Target &target) { targetResolved(target); });
    }
}

void Controller::keyUp() {
    if (m_phase != Phase::Listening || m_latched)
        return;
    if (m_held.elapsed() >= m_waits.holdToSubmit) {
        finishListening();
        return;
    }
    m_latched = true;
    setHint(tr("listening — tap again to finish"));
}

void Controller::startListening() {
    ++m_generation;
    m_phase = Phase::Listening;
    m_latched = false;
    m_resolved = false;
    m_held.start();
    m_waiting.clear();
    m_change.reset();
    m_undo = {};
    m_undoLinger.stop();
    m_error.clear();
    m_banner.clear();
    emit listenRequested();
    emit changed();
}

void Controller::finishListening() {
    m_phase = Phase::Transcribing;
    emit listenFinished();
    emit changed();
}

void Controller::retarget(std::function<void()> then) {
    const Turn *pending = m_conversation.pendingTurn();
    const bool asksTarget = pending && !pending->clarifications.isEmpty()
                            && pending->clarifications.constLast().waitingFor == QLatin1String("target");
    if (!asksTarget) {
        m_resolved = true;
        then();
        return;
    }
    resolveTarget(true, [this, then](const Target &target) {
        if (target.kind == QLatin1String("active_host_selection"))
            m_target = target;
        m_resolved = true;
        if (!m_waiting.isEmpty())
            send(std::exchange(m_waiting, {}), m_waitingInput);
        else
            then();
    });
}

void Controller::targetResolved(const Target &target) {
    m_target = target;
    m_resolved = true;
    if (!m_waiting.isEmpty()) {
        send(std::exchange(m_waiting, {}), m_waitingInput);
        return;
    }
    setHint(target.label);
    QTimer::singleShot(m_waits.editHint, this, [this, generation = m_generation] {
        if (generation == m_generation && m_phase == Phase::Listening && !m_latched)
            setHint(tr("say your edit, then tap"));
    });
}

void Controller::resolveTarget(bool answering, std::function<void(Target)> done) {
    m_desktop.focusedWindow(this, [this, answering, done, generation = m_generation](std::optional<FocusedWindow> window) {
        if (generation != m_generation)
            return;
        Target target;
        target.answering = answering;
        if (!window || m_desktop.isKivi(*window)) {
            finishTarget(target, {}, done);
            return;
        }
        target.window = window;
        if (m_desktop.isSensitive(*window)) {
            target.secure = true;
            finishTarget(target, {}, done);
            return;
        }
        inspectField(target, *window, done);
    });
}

void Controller::inspectField(Target target, const FocusedWindow &window, std::function<void(Target)> done) {
    m_desktop.focusedField(window, this, [this, target, window, done, generation = m_generation](
                                             const FieldState &field) {
        if (generation != m_generation)
            return;
        const bool silentEditor = !field.answered && !m_desktop.isTerminal(window)
                                  && surfaceOf(window.appId, window.title) == Surface::CodeEditor;
        if (!silentEditor) {
            takeField(target, field, done);
            return;
        }
        QTimer::singleShot(m_waits.editorWarmup, this, [this, target, window, done, generation] {
            if (generation != m_generation)
                return;
            m_desktop.focusedField(window, this, [this, target, done, generation](const FieldState &field) {
                if (generation == m_generation)
                    takeField(target, field, done);
            });
        });
    });
}

void Controller::takeField(Target target, const FieldState &field, std::function<void(Target)> done) {
    const FocusedWindow window = *target.window;
    target.fieldId = field.id;
    if (field.secure) {
        target.secure = true;
        finishTarget(target, field, done);
        return;
    }
    if (m_screenContext && !field.wire.isEmpty()) {
        QJsonObject wire = field.wire;
        if (field.value && field.value->isEmpty())
            wire.insert("value", QString());
        target.screen = QJsonObject{{"focused_field", wire}};
    }
    if (!field.selection.isEmpty() && !isSpent(target, field)) {
        takeSelection(target, field, field.selection, false, done);
        return;
    }
    const bool code = surfaceOf(window.appId, window.title) == Surface::CodeEditor;
    const bool emptyField = field.answered && field.editable && field.value && field.value->isEmpty();
    const bool probe = !field.terminal && !m_desktop.isTerminal(window)
                       && (code ? field.answered && field.editable
                                : !emptyField || isGoogleDocs(window.appId, window.title));
    if (probe)
        probeCopy(target, field, true, done);
    else
        tryLastDictation(target, field, done);
}

bool Controller::isSpent(const Target &target, const FieldState &field) const {
    return m_spent.since.isValid() && !m_spent.since.hasExpired(m_waits.selectionSpent)
           && target.window->id == m_spent.windowId && field.id == m_spent.fieldId && field.selection == m_spent.text;
}

void Controller::probeCopy(Target target, const FieldState &field, bool retry, std::function<void(Target)> done) {
    const FocusedWindow window = *target.window;
    m_desktop.copyProbe(window, this, [this, target, field, window, retry, done,
                                       generation = m_generation](const CopyProbe &copy) mutable {
        if (generation != m_generation)
            return;
        const Surface surface = surfaceOf(window.appId, window.title);
        if (copy.outcome == CopyProbe::Unknown) {
            if (retry && surface != Surface::Spreadsheet) {
                probeCopy(target, field, false, done);
                return;
            }
            target.unreadSelection = true;
            refuseTarget(target, field, Keep::CouldNotPut, done);
            return;
        }
        const bool wholeLine = surface == Surface::CodeEditor && copy.text.endsWith('\n');
        const bool elsewhere = surface == Surface::Plain && isBrowser(window.appId)
                               && !isGoogleDocs(window.appId, window.title) && caretKnown(field)
                               && field.value && field.value->size() < kUndoFieldLimit
                               && !field.value->contains(copy.text);
        if (copy.outcome == CopyProbe::Text && !copy.text.isEmpty() && !wholeLine && !elsewhere)
            takeSelection(target, field, copy.text, true, done);
        else
            tryLastDictation(target, field, done);
    });
}

void Controller::takeSelection(Target target, const FieldState &field, const QString &selection, bool fromCopy,
                               std::function<void(Target)> done) {
    const FocusedWindow &window = *target.window;
    const Surface surface = surfaceOf(window.appId, window.title);
    const bool cut = selection.size() > kSelectionLimit;
    const bool editable = fromCopy ? !field.answered || field.editable : field.editable;
    const bool allowed = !cut && !field.terminal && !m_desktop.isTerminal(window) && surface != Surface::Spreadsheet
                         && !(surface == Surface::Canvas && fromCopy);
    target.kind = QStringLiteral("active_host_selection");
    target.label = tr("Editing selection");
    target.text = selection.left(kSelectionLimit);
    target.fromCopy = fromCopy;
    target.editable = editable;
    target.canReplace = editable && allowed;
    if (cut)
        m_banner = tr("that selection is too long — i'll use the first part and keep the result here");
    finishTarget(target, field, done);
}

void Controller::tryLastDictation(Target target, const FieldState &field, std::function<void(Target)> done) {
    const FocusedWindow window = *target.window;
    const bool terminal = field.terminal || m_desktop.isTerminal(window);
    const bool code = surfaceOf(window.appId, window.title) == Surface::CodeEditor;
    const auto last = m_dictations.find(window.appId, QDateTime::currentMSecsSinceEpoch());
    if (target.answering) {
        finishTarget(target, field, done);
        return;
    }
    if (terminal || !last || (code && !(field.answered && field.editable))) {
        writingHere(target, field, done);
        return;
    }
    Target rewrite = target;
    rewrite.kind = QStringLiteral("last_kivi_paste");
    rewrite.label = tr("Editing last dictation");
    rewrite.text = last->pasted;

    const bool readable = field.answered && field.value && !field.id.isEmpty();
    if (!readable) {
        rewrite.editable = field.editable;
        rewrite.canReplace = false;
        rewrite.refuseRewrite = Keep::CouldNotPut;
        finishTarget(rewrite, field, done);
        return;
    }
    const QString value = *field.value;
    const bool verified = !last->fieldId.isEmpty();
    if (value.trimmed().isEmpty() || (verified && (field.id != last->fieldId || value != last->valueAfter))
        || (!verified && surfaceOf(window.appId, window.title) == Surface::Canvas)) {
        m_dictations.forget(window.appId);
        writingHere(target, field, done);
        return;
    }
    qsizetype at = value.lastIndexOf(last->pasted);
    if (!verified && at >= 0 && value.indexOf(last->pasted) != at)
        at = -1;
    const auto abandon = [this, target, field, window, done]() {
        m_dictations.forget(window.appId);
        refuseTarget(target, field, Keep::CouldNotPut, done);
    };
    if (at < 0 || !field.editable) {
        abandon();
        return;
    }
    m_desktop.selectText(window, field.id, int(at), int(last->pasted.size()), this, [this, rewrite, field, window,
                                                                                    abandon, done,
                                                                                    generation = m_generation](
                                                                                       bool ok) mutable {
        const auto restore = [this, window, field] {
            if (field.caret >= 0)
                m_desktop.selectText(window, field.id, field.caret, 0, this, [](bool) {});
        };
        if (generation != m_generation) {
            restore();
            return;
        }
        if (!ok) {
            abandon();
            return;
        }
        m_desktop.focusedField(window, this, [this, rewrite, field, abandon, restore, done, generation](
                                                 const FieldState &selected) mutable {
            if (generation != m_generation || selected.selection != rewrite.text) {
                restore();
                if (generation == m_generation)
                    abandon();
                return;
            }
            rewrite.editable = true;
            rewrite.canReplace = true;
            if (field.caret >= 0)
                rewrite.restoreCaret = field.caret;
            finishTarget(rewrite, field, done);
        });
    });
}

void Controller::refuseTarget(Target target, const FieldState &field, Keep keep,
                              std::function<void(Target)> done) {
    target.refuseRewrite = keep;
    finishTarget(target, field, done);
}

void Controller::writingHere(Target target, const FieldState &field, std::function<void(Target)> done) {
    const FocusedWindow &window = *target.window;
    if (field.terminal || m_desktop.isTerminal(window)) {
        target.kind = QStringLiteral("unsafe_surface_fallback");
    } else if (caretKnown(field)) {
        target.kind = QStringLiteral("focused_destination");
        target.editable = true;
    } else if (surfaceOf(window.appId, window.title) != Surface::Canvas
               && (!field.answered || (field.editable && field.value))) {
        target.kind = QStringLiteral("app_bound_destination");
        target.editable = true;
    }
    if (!target.kind.isEmpty())
        target.label = tr("Writing here");
    finishTarget(target, field, done);
}

void Controller::finishTarget(Target target, const FieldState &field, std::function<void(Target)> done) {
    const QString shown = shownText();
    const bool refused = target.kind.isEmpty() && target.refuseRewrite;
    if (!shown.isEmpty() && !target.answering && !target.secure && !refused && target.kind.isEmpty()) {
        const Turn *turn = m_text.isEmpty() ? selectedTurn() : nullptr;
        target.label = tr("Editing Kivi text");
        target.text = shown;
        target.revisesTurnId = turn ? turn->turnId : QString();
    }
    if (target.label.isEmpty())
        target.label = tr("ask kivi");
    if (target.window && !refused && field.answered && !field.secure && field.value) {
        const auto last = m_dictations.find(target.window->appId, QDateTime::currentMSecsSinceEpoch());
        if (last && !last->raw.isEmpty() && !last->fieldId.isEmpty() && field.id == last->fieldId
            && *field.value == last->valueAfter) {
            target.openingRaw = last->raw;
            target.openingPasted = last->pasted;
            target.openingShown = target.kind == QLatin1String("last_kivi_paste") || target.text == last->pasted;
        }
    }
    done(target);
}

void Controller::instruction(const QString &text) {
    if (m_phase != Phase::Listening && m_phase != Phase::Transcribing)
        return;
    if (text.trimmed().isEmpty()) {
        cancel();
        return;
    }
    m_phase = Phase::Transcribing;
    if (!m_resolved) {
        m_waiting = text;
        m_waitingInput = QStringLiteral("voice");
        return;
    }
    send(text, QStringLiteral("voice"));
}

void Controller::cancel() {
    if (m_phase == Phase::Idle && !m_writing)
        return;
    ++m_generation;
    if (m_phase == Phase::Listening || m_phase == Phase::Transcribing)
        emit listenDiscarded();
    releaseSelection();
    m_requestTimeout.stop();
    m_phase = Phase::Idle;
    m_writing = false;
    if (m_undo.state == UndoOffer::Working) {
        m_undo.state = UndoOffer::LeftAlone;
        m_undo.reason = tr("Kivi couldn’t confirm your text went back into %1.").arg(m_undo.appName);
    }
    m_waiting.clear();
    setHint({});
    emit changed();
}

void Controller::send(const QString &instruction, const QString &input) {
    m_phase = Phase::Requesting;
    m_requestInput = input;
    setHint({});
    emit changed();
    if (!m_account.scope()) {
        fail(refusedMessage());
        return;
    }
    m_requestTimeout.start(m_waits.request);
    auto *ready = new QObject(this);
    auto *limit = new QTimer(ready);
    limit->setSingleShot(true);
    connect(limit, &QTimer::timeout, this, [this, ready, generation = m_generation] {
        ready->deleteLater();
        if (generation != m_generation)
            return;
        ++m_generation;
        fail(tr("Kivi took too long. Try again."));
    });
    limit->start(m_waits.ready);
    m_account.get(QStringLiteral("ready"), ready,
                  [this, ready, limit, instruction, generation = m_generation](bool ok, int status,
                                                                             const QJsonObject &json, const auto &) {
                      limit->stop();
                      ready->deleteLater();
                      if (generation != m_generation)
                          return;
                      if (!ok)
                          fail(status == 0 ? networkMessage() : refusedMessage());
                      else if (!readySupportsHeyKivi(json))
                          fail(refusedMessage());
                      else
                          readScreen(instruction);
                  });
}

void Controller::readScreen(const QString &instruction) {
    if (!m_screenContext || !m_target.window || m_target.secure) {
        post(instruction);
        return;
    }
    m_desktop.screenContext(m_target.window, Kivi::kTimings.desktop.screenContext, this,
                            [this, instruction, generation = m_generation](const Kivi::ScreenContext &context) {
                                if (generation != m_generation)
                                    return;
                                const ScreenProjection projection = projectScreen(
                                    m_target.screen.value("focused_field").toObject(), Kivi::screenContextJson(context));
                                m_target.screen = projection.screen;
                                if (projection.drifted) {
                                    m_target.kind = QStringLiteral("orb_text");
                                    m_target.editable = false;
                                    m_target.canReplace = false;
                                    m_target.refuseRewrite = Keep::TextChanged;
                                }
                                post(instruction);
                            });
}

void Controller::post(const QString &instruction) {
    Ask ask;
    ask.instruction = instruction;
    ask.input = m_requestInput;
    ask.text = m_target.text;
    ask.appId = wireAppId(m_target.window ? m_target.window->appId : QString());
    ask.appName = m_target.window ? appName(m_target.window) : ask.appId;
    ask.targetKind = m_target.kind;
    ask.targetIsEditable = m_target.editable;
    ask.targetCanReplace = m_target.canReplace;
    ask.screen = m_target.screen;
    ask.revisesTurnId = m_target.revisesTurnId;
    ask.openingRaw = m_target.openingRaw;
    ask.openingPasted = m_target.openingPasted;
    ask.openingShown = m_target.openingShown;
    const Request request = buildRequest(m_closed ? Conversation() : m_conversation, ask);
    m_account.post(QStringLiteral("v1/edit"), request.body, this,
                   [this, request, generation = m_generation](bool ok, int status, const QJsonObject &json,
                                                              const auto &) {
                       if (generation != m_generation)
                           return;
                       if (!ok) {
                           fail(status == 0 ? networkMessage() : refusedMessage());
                           return;
                       }
                       m_account.usageChanged();
                       const auto reply = parseReply(json);
                       if (!reply) {
                           fail(refusedMessage());
                           return;
                       }
                       const Applied applied = applyReply(request, *reply);
                       if (applied.failure == QLatin1String("HEY_KIVI_CLARIFICATION_LIMIT"))
                           fail(tr("This conversation is full. Start a new one."));
                       else if (!applied.failure.isEmpty())
                           fail(refusedMessage());
                       else
                           apply(applied);
                   });
}

void Controller::fail(const QString &message) {
    m_requestTimeout.stop();
    m_phase = Phase::Idle;
    releaseSelection();
    const bool question = m_conversation.pendingTurn() && !m_closed
                          && message != tr("This conversation is full. Start a new one.");
    m_error = question ? tr("Couldn’t send your answer. The question is still here.") : message;
    m_open = true;
    setHint({});
    emit changed();
}

void Controller::apply(const Applied &applied) {
    m_requestTimeout.stop();
    m_phase = Phase::Idle;
    m_conversation = applied.conversation;
    m_closed = applied.sessionClosed;
    m_restored = false;
    m_selected = -1;
    m_text.clear();
    m_error.clear();

    if (applied.kind == OutcomeKind::Author) {
        if (m_target.secure) {
            keep(applied.turnId, Keep::Password);
            return;
        }
        if (m_target.refuseRewrite
            && (applied.regime == QLatin1String("edit") || applied.requested == QLatin1String("replace_target"))) {
            keep(applied.turnId, *m_target.refuseRewrite);
            return;
        }
        if (applied.placement == QLatin1String("insert_at_caret")) {
            writeNew(applied);
            return;
        }
        if (applied.placement == QLatin1String("replace_target")) {
            replaceTarget(applied);
            return;
        }
    }
    if (applied.kind != OutcomeKind::Clarify)
        releaseSelection();
    persist();
    m_open = true;
    setHint(applied.kind == OutcomeKind::Clarify ? tr("tell kivi what you mean") : tr("kept in kivi"));
    emit changed();
}

void Controller::placed(const QString &turnId, Keep keep) {
    m_conversation.placed(turnId, keptStatus(keep), keptReason(keep), notPastedLine(keep, appName(m_target.window)));
}

void Controller::keep(const QString &turnId, Keep keep, const QString &banner) {
    m_writing = false;
    placed(turnId, keep);
    releaseSelection();
    persist();
    const QString line = banner.isEmpty() ? keptBanner(keep) : banner;
    if (!line.isEmpty())
        m_banner = line;
    m_open = true;
    setHint(line.isEmpty() ? tr("kept in kivi") : line);
    emit changed();
}

void Controller::replaceTarget(const Applied &applied) {
    if (m_target.refuseRewrite) {
        keep(applied.turnId, *m_target.refuseRewrite);
        return;
    }
    if (!m_target.window || !m_target.canReplace.value_or(false)) {
        keep(applied.turnId, Keep::Nowhere);
        return;
    }
    m_writing = true;
    emit changed();
    m_desktop.focusedWindow(this, [this, applied, generation = m_generation](std::optional<FocusedWindow> window) {
        if (generation != m_generation)
            return;
        if (!sameWindow(window, m_target.window)) {
            keep(applied.turnId, Keep::SwitchedApp);
            return;
        }
        if (m_desktop.isSensitive(*window)) {
            keep(applied.turnId, Keep::Password);
            return;
        }
        m_desktop.focusedField(window, this, [this, applied, window, generation](const FieldState &field) {
            if (generation != m_generation)
                return;
            const QString replacement = keepEdgeSpaces(m_target.text, applied.text);
            const auto write = [this, applied, window, replacement, value = field.value] {
                m_target.restoreCaret.reset();
                m_spent = {window->id, m_target.fieldId, m_target.text, {}};
                m_spent.since.start();
                deliver(applied.turnId, *window, replacement, value, true);
            };
            if (field.secure) {
                keep(applied.turnId, Keep::Password);
            } else if (field.answered && field.id != m_target.fieldId) {
                keep(applied.turnId, Keep::TextChanged);
            } else if (!m_target.fromCopy || (field.answered && !field.selection.isEmpty())) {
                if (field.selection == m_target.text)
                    write();
                else
                    keep(applied.turnId, Keep::TextChanged);
            } else {
                m_desktop.copyProbe(*window, this, [this, applied, write, generation](const CopyProbe &copy) {
                    if (generation != m_generation)
                        return;
                    if (copy.outcome == CopyProbe::Text && copy.text == m_target.text)
                        write();
                    else
                        keep(applied.turnId, Keep::TextChanged);
                });
            }
        });
    });
}

void Controller::writeNew(const Applied &applied) {
    m_writing = true;
    emit changed();
    m_desktop.focusedWindow(this, [this, applied, generation = m_generation](std::optional<FocusedWindow> window) {
        if (generation != m_generation)
            return;
        const QString noTextBox = keptBanner(Keep::Nowhere);
        if (!window || m_desktop.isKivi(*window)) {
            keep(applied.turnId, Keep::Nowhere);
            return;
        }
        if (m_desktop.isSensitive(*window)) {
            keep(applied.turnId, Keep::Password);
            return;
        }
        if (m_desktop.isTerminal(*window)) {
            keep(applied.turnId, Keep::CouldNotPut, noTextBox);
            return;
        }
        m_desktop.focusedField(window, this, [this, applied, window, noTextBox, generation](const FieldState &field) {
            if (generation != m_generation)
                return;
            const Surface surface = surfaceOf(window->appId, window->title);
            const bool code = surface == Surface::CodeEditor;
            const bool otherField = field.answered && !field.id.isEmpty() && !m_target.fieldId.isEmpty()
                                    && field.id != m_target.fieldId;
            const bool hadSelection = m_target.kind == QLatin1String("active_host_selection")
                                      && sameWindow(window, m_target.window) && !otherField;
            const bool emptyField = field.answered && field.editable && field.value && field.value->isEmpty();
            const auto write = [&] {
                if (code && (!isMonacoEditor(window->appId, window->title) || !isPlainText(applied.text)))
                    keep(applied.turnId, Keep::CouldNotPut, noTextBox);
                else
                    deliver(applied.turnId, *window, applied.text, field.value, false);
            };
            if (field.secure)
                keep(applied.turnId, Keep::Password);
            else if (field.terminal)
                keep(applied.turnId, Keep::CouldNotPut, noTextBox);
            else if (!field.selection.isEmpty() || (hadSelection && (m_target.fromCopy || code || !caretKnown(field))))
                keep(applied.turnId, Keep::Selection);
            else if (m_target.unreadSelection && sameWindow(window, m_target.window))
                keep(applied.turnId, Keep::CouldNotPut, noTextBox);
            else if (caretKnown(field) || (emptyField && field.caret >= 0 && !code && surface != Surface::Canvas))
                write();
            else if (field.answered && field.editable && field.value)
                keep(applied.turnId, Keep::CouldNotPut, noTextBox);
            else if (surface == Surface::Canvas || !field.answered || !field.editable)
                keep(applied.turnId, Keep::Nowhere);
            else if (code)
                keep(applied.turnId, Keep::CouldNotPut, noTextBox);
            else
                write();
        });
    });
}

void Controller::deliver(const QString &turnId, const FocusedWindow &window, const QString &text,
                         const std::optional<QString> &before, bool replacing) {
    Delivery delivery;
    delivery.text = text;
    delivery.target = window;
    delivery.requireSameWindow = true;
    m_desktop.deliver(delivery, [self = QPointer<Controller>(this), turnId, window, text, before, replacing,
                                 generation = m_generation](const DeliveryResult &result) {
        if (!self || generation != self->m_generation)
            return;
        if (!result.ok) {
            self->keep(turnId, Keep::CouldNotPut);
            return;
        }
        const auto settle = [self, turnId, window, text, before, replacing](bool verified, const FieldState &after) {
            self->m_writing = false;
            self->m_dictations.forget(window.appId);
            if (!verified) {
                self->placed(turnId, Keep::Unconfirmed);
                self->m_open = true;
            } else {
                self->m_conversation.placed(turnId, QStringLiteral("verified"), {}, {});
                const bool undoable = replacing && surfaceOf(window.appId, window.title) != Surface::CodeEditor
                                      && before->size() < kUndoFieldLimit && after.value->size() < kUndoFieldLimit;
                if (const auto plan = undoable ? undoPlan(*before, *after.value, text) : std::nullopt) {
                    self->m_change = Change{window, after.id, *before, *after.value, text, *plan};
                    self->m_undo = {UndoOffer::Ready, turnId, appName(window), {}};
                }
            }
            self->persist();
            self->setHint(verified ? tr("updated") : tr("kept in kivi"));
            emit self->changed();
        };
        if (!before) {
            settle(false, {});
            return;
        }
        self->readBack(
            self->m_waits.readBack, window,
            [before, text](const FieldState &field) {
                return field.value && *field.value != *before && field.value->contains(text);
            },
            settle);
    });
}

void Controller::readBack(const QList<int> &delays, const FocusedWindow &window,
                          std::function<bool(const FieldState &)> matches,
                          std::function<void(bool, const FieldState &)> done) {
    QTimer::singleShot(delays.value(0), this, [this, delays, window, matches, done, generation = m_generation] {
        if (generation != m_generation)
            return;
        m_desktop.focusedField(window, this, [this, delays, window, matches, done,
                                              generation](const FieldState &field) {
            if (generation != m_generation)
                return;
            if (matches(field))
                done(true, field);
            else if (delays.size() > 1)
                readBack(delays.mid(1), window, matches, done);
            else
                done(false, field);
        });
    });
}

void Controller::releaseSelection() {
    if (const auto caret = std::exchange(m_target.restoreCaret, std::nullopt))
        m_desktop.selectText(m_target.window, m_target.fieldId, *caret, 0, this, [](bool) {});
}

void Controller::undo() {
    if (m_undo.state != UndoOffer::Ready || !m_change)
        return;
    if (m_writing || m_phase != Phase::Idle) {
        finishUndo(UndoOffer::LeftAlone, tr("Kivi is busy with another change. Try again in a moment."));
        return;
    }
    m_writing = true;
    m_undo.state = UndoOffer::Working;
    emit changed();

    const Change change = *m_change;
    const QString app = m_undo.appName;
    const quint64 generation = ++m_generation;
    const QString notFound = tr("Kivi couldn’t find that text in %1 any more, so it left it.").arg(app);
    const QString notConfirmed = tr("Kivi couldn’t confirm your text went back into %1.").arg(app);
    m_desktop.focusedWindow(this, [this, change, app, generation, notFound, notConfirmed](
                                      std::optional<FocusedWindow> window) {
        if (generation != m_generation)
            return;
        if (!sameWindow(window, change.window)) {
            finishUndo(UndoOffer::LeftAlone, notFound);
            return;
        }
        m_desktop.focusedField(window, this, [this, change, app, window, generation, notFound,
                                              notConfirmed](const FieldState &field) {
            if (generation != m_generation)
                return;
            if (field.secure || !field.answered || field.id != change.fieldId || !field.value) {
                finishUndo(UndoOffer::LeftAlone, notFound);
                return;
            }
            if (*field.value != change.after) {
                finishUndo(UndoOffer::LeftAlone, tr("The text in %1 changed since, so Kivi left it.").arg(app));
                return;
            }
            m_desktop.selectText(window, field.id, change.plan.start, change.plan.length, this, [this, change, window,
                                                                                               generation, notFound,
                                                                                               notConfirmed](bool ok) {
                if (generation != m_generation)
                    return;
                if (!ok) {
                    finishUndo(UndoOffer::LeftAlone, notFound);
                    return;
                }
                Delivery delivery;
                delivery.text = change.plan.original;
                delivery.target = window;
                delivery.requireSameWindow = true;
                m_desktop.deliver(delivery, [self = QPointer<Controller>(this), change, window, generation,
                                             notConfirmed](const DeliveryResult &result) {
                    if (!self || generation != self->m_generation)
                        return;
                    if (!result.ok) {
                        self->finishUndo(UndoOffer::LeftAlone, notConfirmed);
                        return;
                    }
                    self->readBack(
                        self->m_waits.readBackUndo,
                        *window,
                        [before = change.before, id = change.fieldId](const FieldState &field) {
                            return field.id == id && field.value == before;
                        },
                        [self, notConfirmed](bool restored, const FieldState &) {
                            if (restored)
                                self->finishUndo(UndoOffer::PutBack);
                            else
                                self->finishUndo(UndoOffer::LeftAlone, notConfirmed);
                        });
                });
            });
        });
    });
}

void Controller::finishUndo(UndoOffer::State state, const QString &reason) {
    m_writing = false;
    m_undo.state = state;
    m_undo.reason = reason;
    if (m_open)
        m_undoLinger.start(m_waits.undoLinger);
    emit changed();
}

void Controller::copyOriginal() {
    if (m_change)
        copy(m_change->plan.original);
}

void Controller::copy(const QString &text) {
    m_desktop.copy(text, [self = QPointer<Controller>(this)](bool ok) {
        if (!self || ok)
            return;
        self->m_banner = tr("Couldn't copy. Try again.");
        emit self->changed();
    });
}

void Controller::restore() {
    const QString account = owner();
    if (account.isEmpty() || !m_conversation.isEmpty())
        return;
    m_conversation = m_store.load(account);
    m_restored = !m_conversation.isEmpty();
    emit changed();
}

void Controller::forget() {
    cancel();
    ++m_generation;
    ++m_signOuts;
    m_conversation = {};
    m_closed = false;
    m_restored = false;
    m_target = {};
    m_dictations.clear();
    m_store.clear();
    m_change.reset();
    m_undo = {};
    closeBox();
}

void Controller::dictationStarted() {
    if (m_undo.state == UndoOffer::None || m_undo.state == UndoOffer::Working)
        return;
    m_change.reset();
    m_undo = {};
    m_undoLinger.stop();
    emit changed();
}

void Controller::dictationHeard() {
    if (m_phase != Phase::Idle)
        return;
    m_dictations.retireOpenings();
    m_change.reset();
    m_undo = {};
    if (m_conversation.isEmpty() && m_text.isEmpty()) {
        emit changed();
        return;
    }
    m_conversation = {};
    m_closed = false;
    m_restored = false;
    m_target = {};
    m_store.clear();
    closeBox();
}

void Controller::dictationDelivered(const FocusedWindow &window, const QString &raw, const QString &pasted) {
    m_change.reset();
    m_undo = {};
    if (pasted.isEmpty() || m_desktop.isKivi(window) || m_desktop.isTerminal(window) || m_desktop.isSensitive(window))
        return;
    const Dictation dictation{window.appId, {}, raw, pasted, {}, QDateTime::currentMSecsSinceEpoch()};
    m_dictations.remember(dictation);
    m_desktop.focusedField(window, this, [this, dictation, signOuts = m_signOuts](const FieldState &field) {
        const auto current = m_dictations.find(dictation.appId, dictation.at);
        if (signOuts != m_signOuts || !current || current->at != dictation.at || current->pasted != dictation.pasted)
            return;
        if (field.secure || field.terminal) {
            m_dictations.forget(dictation.appId);
        } else if (field.answered && field.value && field.value->contains(dictation.pasted)) {
            Dictation read = dictation;
            read.fieldId = field.id;
            read.valueAfter = *field.value;
            m_dictations.remember(read);
        }
    });
}

void Controller::openBox() {
    m_open = true;
    emit changed();
}

void Controller::closeBox() {
    m_open = false;
    m_banner.clear();
    m_error.clear();
    m_text.clear();
    m_undoLinger.stop();
    emit changed();
}

void Controller::showKeptText(const QString &text, const QString &banner) {
    m_text = text;
    m_banner = banner;
    m_error.clear();
    m_open = true;
    emit changed();
}

void Controller::toggleExpanded() {
    m_expanded = !m_expanded;
    emit changed();
}

void Controller::selectEvent(int event) {
    if (event < 0 || event >= eventCount(m_conversation))
        return;
    m_selected = event;
    emit changed();
}

void Controller::followUp() {
    if (m_writing || m_phase != Phase::Idle)
        return;
    if (m_conversation.pendingTurn() && !m_closed) {
        keyDown();
    } else {
        Target target;
        target.label = tr("ask kivi");
        target.text = shownText();
        const Turn *turn = m_text.isEmpty() ? selectedTurn() : nullptr;
        if (turn && turn->kind == OutcomeKind::Author)
            target.revisesTurnId = turn->turnId;
        startListening();
        targetResolved(target);
    }
    m_latched = true;
}

void Controller::answer(const QString &text) {
    const Turn *pending = m_conversation.pendingTurn();
    const QString reply = text.left(kAnswerLimit);
    if (!pending || m_closed || m_writing || m_phase != Phase::Idle || reply.trimmed().isEmpty())
        return;
    ++m_generation;
    m_error.clear();
    m_phase = Phase::Transcribing;
    m_requestInput = QStringLiteral("typed");
    emit changed();
    retarget([this, reply] { send(reply, QStringLiteral("typed")); });
}

void Controller::editText(const QString &text) {
    if (!m_text.isEmpty()) {
        m_text = text;
    } else {
        const Turn *turn = selectedTurn();
        if (!turn || turn->kind != OutcomeKind::Author)
            return;
        for (Turn &stored : m_conversation.turns) {
            if (stored.turnId == turn->turnId)
                stored.text = text;
        }
        persist();
    }
    emit changed();
}

void Controller::askToEdit(const QString &instruction) {
    const QString text = shownText();
    if (m_writing || m_phase != Phase::Idle || text.isEmpty() || instruction.trimmed().isEmpty())
        return;
    const quint64 generation = ++m_generation;
    m_phase = Phase::Requesting;
    m_requestInput = QStringLiteral("box");
    m_requestTimeout.start(m_waits.request);
    emit changed();
    const QJsonObject body{{"text", text},
                           {"mode", "text_edit"},
                           {"persona_slug", "global"},
                           {"edit_request_text", instruction},
                           {"app_bundle_id", "kivi"},
                           {"app_name", "Kivi"}};
    m_account.post(QStringLiteral("v1/edit"), body, this,
                   [this, generation](bool ok, int, const QJsonObject &json, const auto &) {
                       if (generation != m_generation)
                           return;
                       m_requestTimeout.stop();
                       m_phase = Phase::Idle;
                       if (ok)
                           m_account.usageChanged();
                       const QString edited = json.value("text").toString();
                       if (ok && !edited.isEmpty())
                           editText(edited);
                       else
                           m_banner = tr("edit failed — try again");
                       emit changed();
                   });
}

QString Controller::shownText() const {
    if (!m_open)
        return QString();
    if (!m_text.isEmpty())
        return m_text;
    const Turn *turn = selectedTurn();
    return turn && turn->kind == OutcomeKind::Author ? turn->text : QString();
}

int Controller::selected() const {
    const int count = eventCount(m_conversation);
    return m_selected < 0 || m_selected >= count ? count - 1 : m_selected;
}

const Turn *Controller::selectedTurn() const {
    const int turn = selected() - (eventCount(m_conversation) - int(m_conversation.turns.size()));
    return turn < 0 ? nullptr : &m_conversation.turns.at(turn);
}

QVariantMap Controller::box() const {
    const bool plain = !m_text.isEmpty();
    Presentation presentation;
    presentation.selected = selected();
    presentation.expanded = m_expanded;
    presentation.busy = m_phase != Phase::Idle;
    presentation.error = m_error;
    presentation.answerKey = m_answerKey;
    presentation.undo = m_undo;
    const Turn *turn = plain ? nullptr : selectedTurn();
    const bool pending = turn && turn == m_conversation.pendingTurn();
    const bool gone = pending && m_restored
                      && (!turn->revisesTurnId.isEmpty() || turn->targetKind == QLatin1String("last_kivi_paste"));
    QVariantList list = plain ? QVariantList{QVariantMap{{"role", "answer"}, {"text", m_text}}}
                              : sections(m_conversation, presentation);
    if (gone) {
        for (QVariant &section : list) {
            QVariantMap map = section.toMap();
            if (map.value("role") == QLatin1String("input"))
                section = QVariantMap{{"role", "reason"}, {"text", tr("The original text is gone. Start a new one.")}};
        }
    }
    const int count = plain ? 0 : eventCount(m_conversation);
    const QString output = plain ? m_text : outputText(m_conversation, selected());
    return {{"open", m_open},
            {"appName", plain ? QString() : appName(m_conversation.appId)},
            {"sections", list},
            {"expanded", m_expanded},
            {"canExpand", !m_conversation.isEmpty() && !plain},
            {"count", count},
            {"selected", plain ? 0 : selected()},
            {"copyText", output},
            {"editText", shownText()},
            {"followUp", !gone && !presentation.busy && !m_writing && (plain || turn)},
            {"busy", m_phase == Phase::Requesting},
            {"banner", m_banner}};
}

void Controller::setHint(const QString &hint) {
    if (m_hint == hint)
        return;
    m_hint = hint;
    emit hintChanged();
}

void Controller::persist() {
    const QString account = owner();
    if (m_incognito || account.isEmpty())
        return;
    m_store.save(m_closed ? Conversation() : m_conversation, account);
}

QString Controller::owner() const {
    const auto scope = m_account.scope();
    return scope ? scope->userId + '/' + scope->orgId + '/' + scope->workspaceId : QString();
}

} // namespace kivi::take::heykivi
