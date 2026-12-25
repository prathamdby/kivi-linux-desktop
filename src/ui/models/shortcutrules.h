#pragma once

#include "core/types.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace kivi::ui {

// Rules of the Shortcuts list and editor: limits, search, previews, save notes and the sentences that carry a value.
class ShortcutRules {
public:
    static constexpr int triggerLimit = 120;
    static constexpr int textLimit = 16000;
    static constexpr int textCountFrom = 15000;
    static constexpr int shortTitleLimit = 40;
    static constexpr int rowLimit = 400;

    enum class NoteKind {
        None,
        NoLetters,
        Duplicate,
        OneWord,
    };

    enum class SaveFailure {
        Duplicate,
        Limit,
        Gone,
        Other,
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
    // The query is in the phrase or the text, or is heard the same as part of the phrase.
    static bool matches(const QString &trigger, const QString &replacement, const QString &query);

    // Blank lines and the spaces around a line are dropped.
    static QString preview(const QString &text);
    // Starts shortly before the first match when the row would not otherwise reach it.
    static QString excerpt(const QString &text, const QString &query);
    static QString rowPreview(const QString &text, const QString &query);
    static TriggerNote triggerNote(const QString &draftId, const QString &trigger, const QList<Phrase> &phrases);
    static bool canSave(const QString &trigger, const QString &text, bool isNew, bool dirty, bool canCreate,
                        NoteKind note);
    static bool isDirty(const QString &trigger, const QString &text, const QString &baseTrigger,
                        const QString &baseText);
    // Empty until the text nears the limit. A surrogate pair is one character.
    static Message textCount(const QString &text);
    static Message matchCount(int count);
    // Empty while another shortcut can be added, and until the limit is known.
    static Message atLimit(int activeCount, int activeLimit);
    static Message deleted(const QString &trigger);
    static Message deleteFailed(const QString &trigger);
    static Message noMatchTitle(const QString &query);
    static Message noMatchAdd(const QString &query);
    // A conflict is a duplicate phrase unless the reply speaks of the limit. Gone is the caller's to know.
    static SaveFailure saveFailure(int httpStatus, const QString &reply);
    static Message saveError(SaveFailure failure, bool isNew, int activeLimit);

    // The row to select once deletedId has left visibleIds. Empty when it was the only one.
    static QString selectionAfterDelete(const QStringList &visibleIds, const QString &deletedId);

private:
    ShortcutRules() = delete;
};

} // namespace kivi::ui
