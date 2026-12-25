#include "take/heykivi/box.h"

#include "take/heykivi/rules.h"

#include <QCoreApplication>

using namespace Qt::StringLiterals;

namespace kivi::take::heykivi {

void BoxView::close() {
    open = false;
    banner.clear();
    error.clear();
    text.clear();
}

int BoxView::selectedEvent(const Conversation &conversation) const {
    const int count = eventCount(conversation);
    return selected < 0 || selected >= count ? count - 1 : selected;
}

const Turn *BoxView::selectedTurn(const Conversation &conversation) const {
    const int turn = selectedEvent(conversation) - (eventCount(conversation) - int(conversation.turns.size()));
    return turn < 0 ? nullptr : &conversation.turns.at(turn);
}

QString BoxView::shownText(const Conversation &conversation) const {
    if (!open)
        return QString();
    if (!text.isEmpty())
        return text;
    const Turn *turn = selectedTurn(conversation);
    return turn && turn->kind == OutcomeKind::Author ? turn->text : QString();
}

QVariantMap boxMap(const BoxView &view, const Conversation &conversation, const BoxStatus &status) {
    const bool plain = !view.text.isEmpty();
    const int selected = view.selectedEvent(conversation);
    Presentation presentation;
    presentation.selected = selected;
    presentation.expanded = view.expanded;
    presentation.busy = status.busy;
    presentation.error = view.error;
    presentation.answerKey = status.answerKey;
    presentation.undo = status.undo;
    const Turn *turn = plain ? nullptr : view.selectedTurn(conversation);
    const bool pending = turn && turn == conversation.pendingTurn();
    const bool gone = pending && status.restored
                      && (!turn->revisesTurnId.isEmpty() || turn->targetKind == "last_kivi_paste"_L1);
    QVariantList list = plain ? QVariantList{QVariantMap{{u"role"_s, u"answer"_s}, {u"text"_s, view.text}}}
                              : sections(conversation, presentation);
    if (gone) {
        for (QVariant &section : list) {
            if (section.toMap().value(u"role"_s) == "input"_L1)
                section = QVariantMap{
                    {u"role"_s, u"reason"_s},
                    {u"text"_s, Words::tr("The original text is gone. Start a new one.")}};
        }
    }
    return {{u"open"_s, view.open},
            {u"appName"_s, plain ? QString() : appName(conversation.appId)},
            {u"sections"_s, list},
            {u"expanded"_s, view.expanded},
            {u"canExpand"_s, !conversation.isEmpty() && !plain},
            {u"count"_s, plain ? 0 : eventCount(conversation)},
            {u"selected"_s, plain ? 0 : selected},
            {u"copyText"_s, plain ? view.text : outputText(conversation, selected)},
            {u"editText"_s, view.shownText(conversation)},
            {u"followUp"_s, !gone && !status.busy && !status.writing && (plain || turn)},
            {u"busy"_s, status.requesting},
            {u"banner"_s, view.banner}};
}

} // namespace kivi::take::heykivi
