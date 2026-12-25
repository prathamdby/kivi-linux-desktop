#include "take/heykivi/answer_write.h"

#include <QPointer>

#include <utility>

namespace kivi::take::heykivi {

AnswerWrite::AnswerWrite(DesktopPort &desktop, Recent &recent, const Kivi::Timings &timings, const Target &target,
                         const QString &answer, QObject *parent)
    : QObject(parent), m_desktop(desktop), m_recent(recent), m_timings(timings), m_target(target), m_answer(answer) {}

void AnswerWrite::replace(std::function<void(Written)> done) {
    m_done = std::move(done);
    m_desktop.focusedWindow(this, [this](const std::optional<FocusedWindow> &window) {
        if (!sameWindow(window, m_target.window))
            keep(Keep::SwitchedApp);
        else if (m_desktop.isSensitive(*window))
            keep(Keep::Password);
        else
            m_desktop.focusedField(window, this,
                                   [this, window](const FieldState &field) { replaceIn(*window, field); });
    });
}

void AnswerWrite::replaceIn(const FocusedWindow &window, const FieldState &field) {
    const QString replacement = keepEdgeSpaces(m_target.text, m_answer);
    const bool selected = !m_target.fieldId.isEmpty() && field.selection == m_target.text;
    const auto write = [this, window, replacement, before = field.value, selected] {
        if (m_target.held)
            m_target.held->keep();
        m_recent.wroteOver(window.id, m_target.fieldId, m_target.text);
        deliver(window, replacement, before, true, selected);
    };
    if (field.secure) {
        keep(Keep::Password);
    } else if (field.answered && field.id != m_target.fieldId) {
        keep(Keep::TextChanged);
    } else if (!m_target.fromCopy || (field.answered && !field.selection.isEmpty())) {
        if (field.selection == m_target.text)
            write();
        else
            keep(Keep::TextChanged);
    } else {
        m_desktop.copyProbe(window, this, [this, write](const CopyProbe &copy) {
            if (copy.outcome == CopyProbe::Text && copy.text == m_target.text)
                write();
            else
                keep(Keep::TextChanged);
        });
    }
}

void AnswerWrite::insert(std::function<void(Written)> done) {
    m_done = std::move(done);
    if (m_target.held)
        m_target.held->restore(); // new writing does not go over what Kivi selected
    m_desktop.focusedWindow(this, [this](const std::optional<FocusedWindow> &window) {
        if (!window || m_desktop.isKivi(*window))
            keep(Keep::Nowhere);
        else if (m_desktop.isSensitive(*window))
            keep(Keep::Password);
        else if (m_desktop.isTerminal(*window))
            keep(Keep::CouldNotPut, keptBanner(Keep::Nowhere));
        else
            m_desktop.focusedField(window, this,
                                   [this, window](const FieldState &field) { insertIn(*window, field); });
    });
}

void AnswerWrite::insertIn(const FocusedWindow &window, const FieldState &field) {
    const QString noTextBox = keptBanner(Keep::Nowhere);
    const Surface surface = surfaceOf(window.appId, window.title);
    const bool code = surface == Surface::CodeEditor;
    const bool otherField =
        field.answered && !field.id.isEmpty() && !m_target.fieldId.isEmpty() && field.id != m_target.fieldId;
    const bool hadSelection =
        m_target.kind == TargetKind::Selection && sameWindow(window, m_target.window) && !otherField;
    const bool emptyField = field.answered && field.editable && field.value && field.value->isEmpty();
    const auto write = [&] {
        if (code && (!isMonacoEditor(window.appId, window.title) || !isPlainText(m_answer)))
            keep(Keep::CouldNotPut, noTextBox);
        else
            deliver(window, m_answer, field.value, false, false);
    };
    if (field.secure)
        keep(Keep::Password);
    else if (field.terminal)
        keep(Keep::CouldNotPut, noTextBox);
    else if (!field.selection.isEmpty() || (hadSelection && (m_target.fromCopy || code || !caretKnown(field))))
        keep(Keep::Selection);
    else if (m_target.unreadSelection && sameWindow(window, m_target.window))
        keep(Keep::CouldNotPut, noTextBox);
    else if (caretKnown(field) || (emptyField && field.caret >= 0 && !code && surface != Surface::Canvas))
        write();
    else if (field.answered && field.editable && field.value)
        keep(Keep::CouldNotPut, noTextBox);
    else if (surface == Surface::Canvas || !field.answered || !field.editable)
        keep(Keep::Nowhere);
    else if (code)
        keep(Keep::CouldNotPut, noTextBox);
    else
        write();
}

void AnswerWrite::deliver(const FocusedWindow &window, const QString &text, const std::optional<QString> &before,
                          bool replacing, bool selected) {
    Delivery delivery;
    delivery.text = text;
    delivery.target = window;
    delivery.requireSameWindow = true;
    // A selection proven only by a copy shortcut has nothing to be checked against.
    if (replacing && selected)
        delivery.replaces = Replaced{m_target.fieldId, m_target.text};
    m_desktop.deliver(delivery, [this, self = QPointer<AnswerWrite>(this), window, text, before,
                                 replacing](const DeliveryResult &result) {
        if (!self)
            return;
        if (!result.ok) {
            keep(Keep::CouldNotPut);
            return;
        }
        if (!before) {
            finish({{}, {}, window, false, {}});
            return;
        }
        readBack(
            m_desktop, {std::begin(m_timings.heyKivi.readBack), std::end(m_timings.heyKivi.readBack)}, window,
            [before, text](const FieldState &field) {
                return field.value && *field.value != *before && field.value->contains(text);
            },
            this,
            [this, window, text, before, replacing](bool verified, const FieldState &after) {
                Written written{{}, {}, window, verified, {}};
                const bool undoable = verified && replacing
                                      && surfaceOf(window.appId, window.title) != Surface::CodeEditor
                                      && before->size() < kUndoFieldLimit && after.value->size() < kUndoFieldLimit;
                if (const auto plan = undoable ? undoPlan(*before, *after.value, text) : std::nullopt)
                    written.change = Change{window, after.id, *before, *after.value, *plan};
                finish(std::move(written));
            });
    });
}

void AnswerWrite::keep(Keep why, const QString &banner) {
    finish({why, banner, {}, false, {}});
}

void AnswerWrite::finish(Written written) {
    const auto done = std::move(m_done);
    done(std::move(written));
}

} // namespace kivi::take::heykivi
