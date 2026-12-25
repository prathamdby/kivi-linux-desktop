#include "take/heykivi/target_search.h"

#include <QDateTime>
#include <QTimer>

#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::take::heykivi {

namespace {

constexpr int kSelectionLimit = 20000;

} // namespace

TargetSearch::TargetSearch(DesktopPort &desktop, Recent &recent, const Kivi::Timings &timings, SearchOptions options,
                           QObject *parent)
    : QObject(parent), m_desktop(desktop), m_recent(recent), m_timings(timings), m_options(std::move(options)) {}

void TargetSearch::run(std::function<void(Target)> done) {
    m_done = std::move(done);
    m_desktop.focusedWindow(this, [this](const std::optional<FocusedWindow> &window) {
        Target target;
        if (!window || m_desktop.isKivi(*window)) {
            finish(target, {});
            return;
        }
        target.window = window;
        if (m_desktop.isSensitive(*window)) {
            target.secure = true;
            finish(target, {});
            return;
        }
        inspect(target);
    });
}

void TargetSearch::inspect(const Target &target) {
    m_desktop.focusedField(target.window, this, [this, target](const FieldState &field) {
        const bool silentEditor = !field.answered && !m_desktop.isTerminal(*target.window)
                                  && surfaceOf(target.window->appId, target.window->title) == Surface::CodeEditor;
        if (!silentEditor) {
            take(target, field);
            return;
        }
        QTimer::singleShot(m_timings.heyKivi.editorWarmUp, this, [this, target] {
            m_desktop.focusedField(target.window, this,
                                   [this, target](const FieldState &again) { take(target, again); });
        });
    });
}

void TargetSearch::take(Target target, const FieldState &field) {
    const FocusedWindow window = *target.window;
    target.fieldId = field.id;
    if (field.secure) {
        target.secure = true;
        finish(target, field);
        return;
    }
    if (m_options.screenContext && !field.wire.isEmpty()) {
        QJsonObject wire = field.wire;
        if (field.value && field.value->isEmpty())
            wire.insert(u"value"_s, QString());
        target.screen = QJsonObject{{u"focused_field"_s, wire}};
    }
    if (!field.selection.isEmpty()
        && !m_recent.spent().matches(window.id, field.id, field.selection, m_timings.heyKivi.selectionSpent)) {
        takeSelection(target, field, field.selection, false);
        return;
    }
    const bool code = surfaceOf(window.appId, window.title) == Surface::CodeEditor;
    const bool emptyField = field.answered && field.editable && field.value && field.value->isEmpty();
    const bool probe = !field.terminal && !m_desktop.isTerminal(window)
                       && (code ? field.answered && field.editable
                                : !emptyField || isGoogleDocs(window.appId, window.title));
    if (probe)
        probeCopy(target, field, true);
    else
        tryLastDictation(target, field);
}

void TargetSearch::probeCopy(const Target &target, const FieldState &field, bool retry) {
    m_desktop.copyProbe(*target.window, this, [this, target, field, retry](const CopyProbe &copy) {
        const FocusedWindow &window = *target.window;
        const Surface surface = surfaceOf(window.appId, window.title);
        if (copy.outcome == CopyProbe::Unknown) {
            if (retry && surface != Surface::Spreadsheet) {
                probeCopy(target, field, false);
                return;
            }
            Target unread = target;
            unread.unreadSelection = true;
            refuse(unread, field, Keep::CouldNotPut);
            return;
        }
        const bool wholeLine = surface == Surface::CodeEditor && copy.text.endsWith(u'\n');
        const bool elsewhere = surface == Surface::Plain && isBrowser(window.appId)
                               && !isGoogleDocs(window.appId, window.title) && caretKnown(field) && field.value
                               && field.value->size() < kUndoFieldLimit && !field.value->contains(copy.text);
        if (copy.outcome == CopyProbe::Text && !copy.text.isEmpty() && !wholeLine && !elsewhere)
            takeSelection(target, field, copy.text, true);
        else
            tryLastDictation(target, field);
    });
}

void TargetSearch::takeSelection(Target target, const FieldState &field, const QString &selection, bool fromCopy) {
    const FocusedWindow &window = *target.window;
    const Surface surface = surfaceOf(window.appId, window.title);
    const bool cut = selection.size() > kSelectionLimit;
    const bool editable = fromCopy ? !field.answered || field.editable : field.editable;
    const bool allowed = !cut && !field.terminal && !m_desktop.isTerminal(window) && surface != Surface::Spreadsheet
                         && !(surface == Surface::Canvas && fromCopy);
    target.kind = TargetKind::Selection;
    target.label = tr("Editing selection");
    target.text = selection.left(kSelectionLimit);
    target.fromCopy = fromCopy;
    target.editable = editable;
    target.canReplace = editable && allowed;
    if (cut)
        target.warning = tr("that selection is too long — i'll use the first part and keep the result here");
    finish(target, field);
}

void TargetSearch::tryLastDictation(Target target, const FieldState &field) {
    const FocusedWindow window = *target.window;
    const bool terminal = field.terminal || m_desktop.isTerminal(window);
    const bool code = surfaceOf(window.appId, window.title) == Surface::CodeEditor;
    const auto last = m_recent.dictations().find(window.appId, QDateTime::currentMSecsSinceEpoch());
    if (m_options.answering) {
        finish(target, field);
        return;
    }
    if (terminal || !last || (code && !(field.answered && field.editable))) {
        writingHere(target, field);
        return;
    }
    Target rewrite = target;
    rewrite.kind = TargetKind::LastDictation;
    rewrite.label = tr("Editing last dictation");
    rewrite.text = last->pasted;

    if (!field.answered || !field.value || field.id.isEmpty()) {
        rewrite.editable = field.editable;
        rewrite.canReplace = false;
        rewrite.refuseRewrite = Keep::CouldNotPut;
        finish(rewrite, field);
        return;
    }
    const QString value = *field.value;
    if (value.trimmed().isEmpty()) {
        m_recent.dictations().forget(window.appId);
        writingHere(target, field);
        return;
    }
    const bool verified = !last->valueAfter.isEmpty();
    const bool otherField = !last->fieldId.isEmpty() && field.id != last->fieldId;
    if (!verified && otherField) {
        m_recent.dictations().forget(window.appId);
        refuse(target, field, Keep::CouldNotPut);
        return;
    }
    if ((verified && (otherField || value != last->valueAfter))
        || (!verified && surfaceOf(window.appId, window.title) == Surface::Canvas)) {
        m_recent.dictations().forget(window.appId);
        writingHere(target, field);
        return;
    }
    qsizetype at = value.lastIndexOf(last->pasted);
    if (!verified && at >= 0 && value.indexOf(last->pasted) != at)
        at = -1;
    if (at < 0 || !field.editable) {
        m_recent.dictations().forget(window.appId);
        refuse(target, field, Keep::CouldNotPut);
        return;
    }
    selectDictation(rewrite, field, int(at), int(last->pasted.size()));
}

void TargetSearch::selectDictation(const Target &rewrite, const FieldState &field, int at, int length) {
    m_selection = std::make_shared<HeldSelection>(m_desktop, rewrite.window, field.id, field.caret, parent());
    const auto abandon = [this, rewrite, field] {
        m_selection.reset();
        m_recent.dictations().forget(rewrite.window->appId);
        Target plain = rewrite;
        plain.kind = TargetKind::None;
        plain.label.clear();
        plain.text.clear();
        refuse(plain, field, Keep::CouldNotPut);
    };
    m_desktop.selectText(rewrite.window, field.id, at, length, this, [this, rewrite, field, abandon](bool ok) {
        if (!ok) {
            m_selection->keep();
            abandon();
            return;
        }
        m_desktop.focusedField(rewrite.window, this, [this, rewrite, field, abandon](const FieldState &selected) {
            if (selected.selection != rewrite.text) {
                abandon();
                return;
            }
            Target target = rewrite;
            target.editable = true;
            target.canReplace = true;
            target.held = std::move(m_selection);
            finish(target, field);
        });
    });
}

void TargetSearch::refuse(Target target, const FieldState &field, Keep keep) {
    target.refuseRewrite = keep;
    finish(target, field);
}

void TargetSearch::writingHere(Target target, const FieldState &field) {
    const FocusedWindow &window = *target.window;
    if (field.terminal || m_desktop.isTerminal(window)) {
        target.kind = TargetKind::UnsafeSurface;
    } else if (caretKnown(field)) {
        target.kind = TargetKind::FocusedDestination;
        target.editable = true;
    } else if (surfaceOf(window.appId, window.title) != Surface::Canvas
               && (!field.answered || (field.editable && field.value))) {
        target.kind = TargetKind::AppBoundDestination;
        target.editable = true;
    }
    if (target.kind != TargetKind::None)
        target.label = tr("Writing here");
    finish(target, field);
}

void TargetSearch::finish(Target target, const FieldState &field) {
    const bool refused = target.kind == TargetKind::None && target.refuseRewrite;
    if (!m_options.shown.text.isEmpty() && !m_options.answering && !target.secure && !refused
        && target.kind == TargetKind::None) {
        target.label = tr("Editing Kivi text");
        target.text = m_options.shown.text;
        target.revisesTurnId = m_options.shown.turnId;
    }
    if (target.label.isEmpty())
        target.label = tr("ask kivi");
    if (target.window && !refused && field.answered && !field.secure && field.value) {
        const auto last = m_recent.dictations().find(target.window->appId, QDateTime::currentMSecsSinceEpoch());
        if (last && !last->raw.isEmpty() && !last->valueAfter.isEmpty() && field.id == last->fieldId
            && *field.value == last->valueAfter) {
            target.openingRaw = last->raw;
            target.openingPasted = last->pasted;
            target.openingShown = target.kind == TargetKind::LastDictation || target.text == last->pasted;
        }
    }
    const auto done = std::move(m_done);
    done(std::move(target));
}

} // namespace kivi::take::heykivi
