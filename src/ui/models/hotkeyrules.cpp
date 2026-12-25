#include "ui/models/hotkeyrules.h"

#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

using kivi::core::HotkeyChord;

QString modifierFamily(const QString &token) {
    for (const QString &family : {u"Ctrl"_s, u"Alt"_s, u"Shift"_s, u"Super"_s}) {
        if (token == family || token.startsWith(family + u'_'))
            return family;
    }
    return {};
}

QStringList otherKeys(const HotkeyChord &chord) {
    QStringList keys;
    for (const QString &token : chord.tokens) {
        if (modifierFamily(token).isEmpty())
            keys.append(token);
    }
    return keys;
}

QSet<QString> families(const HotkeyChord &chord) {
    QSet<QString> found;
    for (const QString &token : chord.tokens) {
        const QString family = modifierFamily(token);
        if (!family.isEmpty())
            found.insert(family);
    }
    return found;
}

// A modifier without a side matches either side. Two sided tokens of one family do not.
bool compatible(const QString &a, const QString &b) {
    if (a == b)
        return true;
    const QString family = modifierFamily(a);
    return !family.isEmpty() && family == modifierFamily(b) && (a == family || b == family);
}

bool fitsInside(const HotkeyChord &part, const HotkeyChord &whole) {
    QStringList free = whole.tokens;
    QStringList pending;
    for (const QString &token : part.tokens) {
        if (!free.removeOne(token))
            pending.append(token);
    }
    for (const QString &token : pending) {
        const auto match = std::find_if(free.begin(), free.end(),
                                        [&](const QString &other) { return compatible(token, other); });
        if (match == free.end())
            return false;
        free.erase(match);
    }
    return true;
}

bool sameKeys(const HotkeyChord &a, const HotkeyChord &b) {
    return a.tokens.size() == b.tokens.size() && fitsInside(a, b);
}

// Pressing `whole` is certain to press every key of `part`.
bool alwaysPresses(const HotkeyChord &whole, const HotkeyChord &part) {
    for (const QString &token : part.tokens) {
        const bool pressed = std::any_of(whole.tokens.begin(), whole.tokens.end(), [&](const QString &other) {
            return other == token || modifierFamily(other) == token;
        });
        if (!pressed)
            return false;
    }
    return true;
}

Message sentence(const char *source, const HotkeyChord &chord) {
    return {source, {HotkeyRules::describe(chord).english()}, {}};
}

} // namespace

Message heyMovedNotice(const kivi::core::HotkeyChord &moved) {
    return sentence(QT_TRANSLATE_NOOP("Kivi",
                                      "Your Hey Kivi key clashed with your Kivi key, so Kivi changed it to %1."),
                    moved);
}

HotkeyVerdict HotkeyRules::assess(const HotkeyChord &chord) {
    if (!otherKeys(chord).isEmpty() && families(chord).isEmpty()) {
        return {HotkeyRisk::Warn,
                {QT_TRANSLATE_NOOP("Kivi", "Heads up: a lone key stops typing in other apps. Add a modifier."),
                 {},
                 {}}};
    }
    return {};
}

Message HotkeyRules::refusal(const HotkeyChord &talk, const HotkeyChord &hey, bool editingHey) {
    if (sameKeys(talk, hey)) {
        if (!editingHey)
            return sentence(QT_TRANSLATE_NOOP("Kivi", "That's your Hey Kivi key (%1). Pick a different key."), hey);
        return sentence(QT_TRANSLATE_NOOP("Kivi", "That's your talk hotkey (%1). Pick a different key."), talk);
    }
    if (hey.tokens.size() < talk.tokens.size() && fitsInside(hey, talk)) {
        if (!editingHey) {
            return sentence(
                QT_TRANSLATE_NOOP(
                    "Kivi",
                    "Every press would also fire Hey Kivi (%1), so it could never dictate. Pick a different key."),
                hey);
        }
        return sentence(
            QT_TRANSLATE_NOOP("Kivi",
                              "Hey Kivi would fire every time you press your Kivi key (%1). Pick a different key."),
            talk);
    }
    return {};
}

Message HotkeyRules::overlap(const HotkeyChord &talk, const HotkeyChord &hey) {
    if (talk.tokens.size() >= hey.tokens.size() || !alwaysPresses(hey, talk))
        return {};
    QStringList extra = hey.tokens;
    for (const QString &token : talk.tokens) {
        const auto match = std::find_if(extra.begin(), extra.end(), [&](const QString &other) {
            return other == token || modifierFamily(other) == token;
        });
        if (match != extra.end())
            extra.erase(match);
    }
    const std::optional<HotkeyChord> keys = kivi::core::makeHotkeyChord(extra);
    if (!keys)
        return {};
    return {QT_TRANSLATE_NOOP("Kivi",
                              "Heads up: Hey Kivi starts with your Kivi key. Press %1 within half a second to switch "
                              "to Hey Kivi; later, Kivi keeps dictating."),
            {describe(*keys).english()},
            {}};
}

HotkeyChord HotkeyRules::heyFallback(const HotkeyChord &talk, const HotkeyChord &heyDefault) {
    if (refusal(talk, heyDefault, true).isEmpty())
        return heyDefault;
    const bool talkUsesAll = families(talk).size() == 4;
    const QStringList additions = QStringList{u"Ctrl_L"_s,  u"Shift_L"_s, u"Ctrl_R"_s, u"Shift_R"_s,
                                              u"Super_L"_s, u"Super_R"_s, u"Alt_L"_s,  u"Alt_R"_s}
                                  + kivi::core::hotkeyKeys();
    for (const QString &addition : additions) {
        if (talk.contains(addition) || talk.contains(modifierFamily(addition)))
            continue;
        const HotkeyChord chord = *kivi::core::makeHotkeyChord(talk.tokens + QStringList{addition});
        if (talkUsesAll || families(chord).size() < 4)
            return chord;
    }
    return heyDefault;
}

bool HotkeyRules::pasteLastOk(const HotkeyChord &paste, const HotkeyChord &talk,
                              const std::optional<HotkeyChord> &hey) {
    const QStringList others = otherKeys(paste);
    if (families(paste).isEmpty() || others.size() != 1 || others.first() == u"F12"_s)
        return false;
    return !fitsInside(talk, paste) && !(hey && fitsInside(*hey, paste));
}

Message HotkeyRules::describe(const HotkeyChord &chord) {
    QStringList caps;
    for (const QString &token : chord.tokens)
        caps.append(kivi::core::hotkeyKeyLabel(token));
    return Message::text(caps.join(u" + "_s));
}

HotkeyRules::HeyBinding HotkeyRules::loadHey(const std::optional<QString> &stored, const HotkeyChord &talk,
                                             const HotkeyChord &heyDefault) {
    HeyBinding binding;
    binding.stored = stored;
    if (stored && stored->isEmpty())
        return binding;
    const std::optional<HotkeyChord> parsed = stored ? kivi::core::parseHotkeyChord(*stored) : std::nullopt;
    const HotkeyChord current = parsed ? *parsed : heyDefault;
    if (refusal(talk, current, true).isEmpty()) {
        binding.chord = current;
        return binding;
    }
    const HotkeyChord fallback = heyFallback(talk, heyDefault);
    binding.chord = fallback;
    binding.stored = fallback == heyDefault ? std::nullopt : std::optional<QString>(fallback.storage());
    binding.repaired = true;
    return binding;
}

} // namespace kivi::ui
