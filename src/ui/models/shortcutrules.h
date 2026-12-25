#pragma once

#include "core/types.h"

#include <QList>
#include <QString>

// Text rules for a shortcut phrase: limits, titles, match marks, and save notes.
namespace kivi::ui {

class ShortcutRules {
public:
    static constexpr int triggerLimit = 120;
    static constexpr int textLimit = 16000;
    static constexpr int textCountFrom = 15000;
    static constexpr int shortTitleLimit = 40;

    enum class NoteKind {
        None,
        NoLetters,
        Duplicate,
        OneWord,
    };

    struct Range {
        int start = 0;
        int length = 0;
    };

    struct Phrase {
        QString id;
        QString trigger;
    };

    struct TriggerNote {
        NoteKind kind = NoteKind::None;
        QString duplicateId;
        Message message;
    };

    static QString clamp(const QString &value, int limit);
    static QString shortTitle(const QString &value, int limit = shortTitleLimit);
    static QList<Range> matchRanges(const QString &text, const QString &query);
    static TriggerNote triggerNote(const QString &draftId, const QString &trigger, const QList<Phrase> &phrases);
    static bool canSave(const QString &trigger, const QString &text, bool isNew, bool dirty, bool canCreate,
                        NoteKind note);
    static QString groupedCount(int count);
    static Message textCount(int count);
    static Message matchCount(int count);
    // True only when the pages seen so far have no further page.
    static bool refreshComplete(bool stillHasMore);

private:
    ShortcutRules() = delete;
};

} // namespace kivi::ui
