#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace Kivi {

// Pure spoken-shortcut rules ported from Kivi's reference implementation
// (ShortcutsRules, ShortcutsTriggerNote, ShortcutsCopy, SpokenShortcutLimits
// and ShortcutsStore.MutationMessage). Nothing here owns state, does I/O,
// touches the network, or depends on QObject, so callers and tests can use it
// directly on any shortcut list.
//
// Lengths are counted in Unicode scalars (code points), matching the
// reference's Rune/TextElement counting rather than QString's UTF-16 units.

inline constexpr int kShortcutTriggerMaxScalars = 120;
inline constexpr int kShortcutReplacementMaxScalars = 16000;
inline constexpr int kShortcutDescriptionMaxScalars = 1000;

// Normalizes a trigger for duplicate/equality checks:
//   * lowercases with locale-independent QString::toLower(), mirroring the
//     reference's ToLowerInvariant pass;
//   * maps curly single quotes U+2018/U+2019 to ' and curly double quotes
//     U+201C/U+201D to ";
//   * keeps Unicode letters and numbers plus ' and " (grapheme clusters whose
//     first scalar is a letter or number are kept whole, so combining marks
//     stay attached to their base, matching the reference);
//   * collapses every run of other characters (spaces, punctuation,
//     symbols, emoji, ...) between kept characters into one ASCII space;
//   * drops leading and trailing separators (the result is effectively
//     trimmed and never has a leading, trailing, or doubled space).
// Returns an empty string when no letter, number, or quote survives; that is
// the reference's "no letters" state, distinct from a blank trigger.
QString normalizeShortcutTrigger(const QString &value);

// Unicode scalar count: surrogate pairs count as one, every other UTF-16
// unit (including unpaired surrogates) counts as one.
int shortcutScalarCount(const QString &value);

// Grapheme-safe scalar truncation, matching ShortcutsRules.Clamp: returns
// `value` unchanged when it fits; otherwise returns the longest prefix whose
// grapheme clusters total at most `maxScalars` scalars (a cluster that would
// cross the limit is omitted whole). A non-positive limit yields an empty
// string.
QString truncateShortcutToScalars(const QString &value, int maxScalars);

// True when the normalized trigger is a single word: non-empty and containing
// no separator space. Blank and no-letters triggers return false; callers
// should report hasNoLetters()/validation first, mirroring ShortcutsTriggerNote
// where NoLetters wins before the OneWord hint.
bool isSingleWordTrigger(const QString &trigger);

// True when the trigger is non-blank but normalizes to nothing (punctuation-
// only, symbol-only, emoji-only, ...): reference ShortcutsTriggerNote::NoLetters
// ("Use at least one letter or number."). A blank/whitespace-only trigger
// returns false; validation reports that case instead.
bool hasNoLetters(const QString &trigger);

// Minimal existing-shortcut record used for duplicate checks.
struct ShortcutTriggerEntry {
    QString id;
    QString trigger;
};

// True when another shortcut has the same normalized trigger.
//   * `trigger` and every existing trigger are normalized internally, so
//     passing an already-normalized trigger is safe and idempotent.
//   * An entry whose id equals `excludeId` is ignored (editing an existing
//     shortcut must not conflict with itself). An empty `excludeId` excludes
//     nothing.
//   * A blank or no-letters candidate (normalized empty) never reports a
//     duplicate; those are handled by validation/NoLetters instead.
bool hasDuplicateTrigger(const QString &trigger,
                         const QList<ShortcutTriggerEntry> &existing,
                         const QString &excludeId = QString());

// Convenience overload for callers without ids. Neither side needs to be
// pre-normalized; a pre-normalized candidate is also fine.
bool hasDuplicateTrigger(const QString &trigger, const QStringList &existingTriggers);

enum class ShortcutValidationKind {
    Ok,
    TriggerBlank,
    ReplacementBlank,
    TriggerTooLong,
    ReplacementTooLong,
    DescriptionTooLong,
};

// Result of validateShortcut(). `message` carries the reference's exact
// user-facing copy (including its ASCII apostrophes and em dash); it is empty
// when kind == Ok.
struct ShortcutValidationResult {
    ShortcutValidationKind kind = ShortcutValidationKind::Ok;
    QString message;

    bool ok() const { return kind == ShortcutValidationKind::Ok; }
};

// Validates create/edit payloads in the reference's order:
//   1. blank trigger   -> "say what you'd speak — the trigger can't be empty"
//   2. blank replacement -> "add the text the trigger should expand to"
//   3. trigger > 120 scalars   -> "triggers max out at 120 characters"
//   4. replacement > 16000 scalars -> "replacements max out at 16,000 characters"
//   5. description > 1000 scalars -> "descriptions max out at 1,000 characters"
// Blank means whitespace-only (QString::trimmed().isEmpty()). An empty
// description is valid; a null/absent description is represented as empty.
ShortcutValidationResult validateShortcut(const QString &trigger,
                                          const QString &replacement,
                                          const QString &description = QString());

enum class ShortcutConflictKind {
    Other,
    Duplicate,
    ActiveLimit,
};

// Result of classifyShortcutConflict(). isConflict() is true only for a 409.
struct ShortcutConflict {
    ShortcutConflictKind kind = ShortcutConflictKind::Other;

    bool isConflict() const { return kind != ShortcutConflictKind::Other; }
};

// Classifies a shortcut mutation failure from HTTP status and response body,
// matching ShortcutsStore.MutationMessage/Report:
//   * 409 and body contains "limit" (case-insensitive) -> ActiveLimit
//     ("You've reached the shortcut limit." server message);
//   * any other 409 -> Duplicate ("That spoken phrase is already in use.");
//   * every other status, including 5xx and transport/not-a-number values,
//     -> Other (callers use their generic add/save fallback copy).
// The reference never inspects the body of a non-409 response.
ShortcutConflict classifyShortcutConflict(int httpStatus, const QString &body);

} // namespace Kivi
