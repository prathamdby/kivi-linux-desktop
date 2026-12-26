#include "ui/models/stylevoices.h"

#include "core/style_names.h"
#include "ui/models/text.h"

#include <QVariantList>

namespace kivi::ui {

namespace {

Message say(const char *text) {
    return Message{text, {}, {}};
}

QString voiceKey(StyleVoice voice) {
    switch (voice) {
    case StyleVoice::Personal:
        return QStringLiteral("personal");
    case StyleVoice::Work:
        return QStringLiteral("work");
    case StyleVoice::Email:
        return QStringLiteral("email");
    case StyleVoice::Developer:
        return QStringLiteral("developer");
    case StyleVoice::Other:
        return QStringLiteral("other");
    }
    return QStringLiteral("other");
}

QString toneKey(StyleTone tone) {
    if (tone == StyleTone::Casual)
        return QStringLiteral("casual");
    if (tone == StyleTone::Formal)
        return QStringLiteral("formal");
    return QStringLiteral("balanced");
}

QString cardFor(StyleTone tone) {
    if (tone == StyleTone::Casual)
        return Kivi::normalizeStyleCard(QStringLiteral("custom"));
    if (tone == StyleTone::Formal)
        return Kivi::normalizeStyleCard(QStringLiteral("formal"));
    return Kivi::normalizeStyleCard(QString());
}

const char *exampleApp(StyleVoice voice) {
    switch (voice) {
    case StyleVoice::Personal:
        return "WhatsApp";
    case StyleVoice::Work:
        return "Slack";
    case StyleVoice::Email:
        return "Gmail";
    case StyleVoice::Developer:
        return "Codex";
    case StyleVoice::Other:
        return "Notion";
    }
    return "Notion";
}

const char *saysFor(StyleVoice voice) {
    switch (voice) {
    case StyleVoice::Personal:
        return QT_TRANSLATE_NOOP("Kivi",
            "Texts to friends and family. Kivi fixes the stumbles but keeps your words, slang "
            "and language mix.");
    case StyleVoice::Work:
        return QT_TRANSLATE_NOOP("Kivi",
            "Slack and Teams messages that are easy to scan. Names, @handles and links stay "
            "exact, and lists appear when you list things.");
    case StyleVoice::Email:
        return QT_TRANSLATE_NOOP("Kivi",
            "Say “write an email to Maya…” and Kivi writes the whole thing: greeting, body, "
            "sign-off. Dictate straight into an email and it just tidies what you said.");
    case StyleVoice::Developer:
        return QT_TRANSLATE_NOOP("Kivi",
            "For editors, terminals and AI prompts. Commands, file names and errors stay exactly "
            "as you said them.");
    case StyleVoice::Other:
        return QT_TRANSLATE_NOOP("Kivi",
            "Plain clean-up for every other app. Kivi doesn’t guess what you’re writing; it just "
            "tidies it.");
    }
    return QT_TRANSLATE_NOOP("Kivi",
        "Plain clean-up for every other app. Kivi doesn’t guess what you’re writing; it just "
        "tidies it.");
}

const char *appsFor(StyleVoice voice) {
    switch (voice) {
    case StyleVoice::Personal:
        return QT_TRANSLATE_NOOP("Kivi", "personal messaging apps");
    case StyleVoice::Work:
        return QT_TRANSLATE_NOOP("Kivi", "work messaging apps");
    case StyleVoice::Email:
        return QT_TRANSLATE_NOOP("Kivi", "email apps");
    case StyleVoice::Developer:
        return QT_TRANSLATE_NOOP("Kivi", "Developer apps");
    case StyleVoice::Other:
        return QT_TRANSLATE_NOOP("Kivi", "all other apps");
    }
    return QT_TRANSLATE_NOOP("Kivi", "all other apps");
}

const char *titleFor(StyleVoice voice) {
    switch (voice) {
    case StyleVoice::Personal:
        return QT_TRANSLATE_NOOP("Kivi", "Personal messaging");
    case StyleVoice::Work:
        return QT_TRANSLATE_NOOP("Kivi", "Work messaging");
    case StyleVoice::Email:
        return QT_TRANSLATE_NOOP("Kivi", "Email");
    case StyleVoice::Developer:
        return QT_TRANSLATE_NOOP("Kivi", "Developer");
    case StyleVoice::Other:
        return QT_TRANSLATE_NOOP("Kivi", "Other apps");
    }
    return QT_TRANSLATE_NOOP("Kivi", "Other apps");
}

bool documentFor(StyleVoice voice) {
    return voice == StyleVoice::Email || voice == StyleVoice::Developer || voice == StyleVoice::Other;
}

const char *exampleFor(StyleVoice voice, StyleTone tone) {
    switch (voice) {
    case StyleVoice::Personal:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi",
                "hey ngl i’m so tired today, idk if i can make it tonight but i’ll call you after "
                "dinner ok");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi",
                "Hey, I’m not gonna lie, I’m so tired today. I don’t know if I can make it tonight, "
                "but I’ll call you after dinner, okay?");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi",
                "Hey, I’m not gonna lie, I’m so tired today. Idk if I can make it tonight, but I’ll "
                "call you after dinner, ok?");
        }
        break;
    case StyleVoice::Work:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi",
                "hey Priya, FYI the launch review moved to Thursday at 3. idk if design is ready, "
                "can you check with Arjun and let me know by EOD?");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi",
                "Hey Priya, for your information, the launch review has moved to Thursday at 3. I "
                "don’t know whether design is ready, so can you check with Arjun and let me know by "
                "end of day?");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi",
                "Hey Priya, FYI the launch review moved to Thursday at 3. I don’t know if design is "
                "ready, so can you check with Arjun and let me know by EOD?");
        }
        break;
    case StyleVoice::Email:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi",
                "Hi Maya,\n"
                "\n"
                "The launch review moved to Thursday at 3. Can you send the final numbers by "
                "Wednesday noon? I can’t make the dry run.\n"
                "\n"
                "Thanks,\n"
                "Pranav");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi",
                "Dear Maya,\n"
                "\n"
                "The launch review has been moved to Thursday at 3 PM. Could you send the final "
                "numbers by noon on Wednesday? I will not be able to attend the dry run.\n"
                "\n"
                "Kind regards,\n"
                "Pranav");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi",
                "Hi Maya,\n"
                "\n"
                "The launch review has moved to Thursday at 3 PM. Can you send the final numbers by "
                "noon on Wednesday? I can’t attend the dry run.\n"
                "\n"
                "Best,\n"
                "Pranav");
        }
        break;
    case StyleVoice::Developer:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi",
                "Token refresh in the auth service fails on an expired session. Retry once with a "
                "fresh token; don’t touch the login flow. Add an expired-session test, then run the "
                "auth tests.");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi",
                "Goal\n"
                "Retry token refresh once with a fresh token when the session has expired.\n"
                "\n"
                "Context\n"
                "Token refresh in the auth service fails on an expired session.\n"
                "\n"
                "Constraints\n"
                "- Don’t touch the login flow.\n"
                "\n"
                "Validation\n"
                "- Add a test for the expired-session case.\n"
                "- Run the auth tests.");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi",
                "In the auth service, token refresh fails when the session has expired. Can you make "
                "it retry once with a fresh token? Don’t touch the login flow. Add a test for the "
                "expired-session case, then run the auth tests.");
        }
        break;
    case StyleVoice::Other:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi",
                "Offsite: book venue by Friday. Budget around ₹2 lakh. Rahul on travel. Agenda early "
                "next week, I think.");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi",
                "Offsite plan:\n"
                "- Book the venue by Friday.\n"
                "- The budget is around ₹2 lakh.\n"
                "- Rahul is handling travel.\n"
                "\n"
                "I think we should send the agenda early next week.");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi",
                "For the offsite, we need to book the venue by Friday. The budget is around ₹2 lakh, "
                "and Rahul is handling travel. I think we should send the agenda early next week.");
        }
        break;
    }
    return exampleFor(StyleVoice::Other, StyleTone::Balanced);
}

const char *hintFor(StyleVoice voice, StyleTone tone) {
    switch (voice) {
    case StyleVoice::Personal:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi", "Very casual, all lowercase, ngl and idk, no full stop.");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi", "Polished, complete sentences, nothing shortened.");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi", "Natural, normal capitals, light shorthand.");
        }
        break;
    case StyleVoice::Work:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi", "Lowercase and quick, with shorthand like idk and EOD.");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi", "Everything spelled out, full punctuation.");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi", "Clear, sentence case, common work shorthand kept.");
        }
        break;
    case StyleVoice::Email:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi", "Friendly, Hi and Thanks, plain words.");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi", "Formal, Dear and Kind regards, no contractions.");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi", "Professional, Hi and Best, complete sentences.");
        }
        break;
    case StyleVoice::Developer:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi", "Concise, the same instructions, tightened.");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi", "Structured, goal, context, constraints and checks for an agent.");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi", "Clear, clean sentences in the order you said them.");
        }
        break;
    case StyleVoice::Other:
        switch (tone) {
        case StyleTone::Casual:
            return QT_TRANSLATE_NOOP("Kivi", "Minimal, short fragments, only what matters.");
        case StyleTone::Formal:
            return QT_TRANSLATE_NOOP("Kivi", "Polished, complete sentences, laid out clearly.");
        case StyleTone::Balanced:
            return QT_TRANSLATE_NOOP("Kivi", "Balanced, clean sentences, your words kept.");
        }
        break;
    }
    return hintFor(StyleVoice::Other, StyleTone::Balanced);
}

QVariantMap toneMap(const StyleToneCopy &tone) {
    const QString name = shown(tone.name);
    const QString example = shown(tone.example);
    const Message writes{QT_TRANSLATE_NOOP("Kivi", "Kivi writes, %1: %2"), {name, example}, {}};
    return {{QStringLiteral("tone"), toneKey(tone.tone)},
            {QStringLiteral("card"), cardFor(tone.tone)},
            {QStringLiteral("name"), name},
            {QStringLiteral("description"), shown(tone.description)},
            {QStringLiteral("example"), example},
            {QStringLiteral("writes"), shown(writes)}};
}

} // namespace

StyleVoice StyleVoices::fromName(const QString &canonicalName) {
    const QString name = canonicalName.trimmed().toLower();
    if (name == QLatin1String("personal messaging"))
        return StyleVoice::Personal;
    if (name == QLatin1String("work messaging") || name == QLatin1String("messaging")
        || name == QLatin1String("sales & support"))
        return StyleVoice::Work;
    if (name == QLatin1String("email") || name == QLatin1String("mail"))
        return StyleVoice::Email;
    if (name == QLatin1String("developer"))
        return StyleVoice::Developer;
    return StyleVoice::Other;
}

bool StyleVoices::isGlobal(const QJsonObject &persona) {
    const QString slug = Kivi::normalizeStylePersonaSlug(persona.value(QLatin1String("slug")).toString());
    return persona.value(QLatin1String("is_global")).toBool(slug == QLatin1String("global"));
}

StyleVoice StyleVoices::ofPersona(const QJsonObject &persona) {
    if (isGlobal(persona))
        return StyleVoice::Other;
    return fromName(persona.value(QLatin1String("display_name")).toString());
}

StyleVoiceCopy StyleVoices::copy(StyleVoice voice) {
    StyleVoiceCopy result;
    result.voice = voice;
    result.title = say(titleFor(voice));
    result.says = say(saysFor(voice));
    result.appsPhrase = say(appsFor(voice));
    result.document = documentFor(voice);
    return result;
}

QVector<StyleToneCopy> StyleVoices::tones(StyleVoice voice) {
    QVector<StyleToneCopy> result;
    const StyleTone order[] = {StyleTone::Casual, StyleTone::Balanced, StyleTone::Formal};
    for (const StyleTone tone : order) {
        StyleToneCopy copy;
        copy.tone = tone;
        copy.name = say(tone == StyleTone::Casual   ? QT_TRANSLATE_NOOP("Kivi", "Casual")
                        : tone == StyleTone::Formal ? QT_TRANSLATE_NOOP("Kivi", "Formal")
                                                    : QT_TRANSLATE_NOOP("Kivi", "Balanced"));
        copy.description = say(hintFor(voice, tone));
        copy.example = say(exampleFor(voice, tone));
        result.append(copy);
    }
    return result;
}

QVector<StyleVoice> StyleVoices::all() {
    return {StyleVoice::Personal, StyleVoice::Work, StyleVoice::Email, StyleVoice::Developer,
            StyleVoice::Other};
}

QVariantMap styleVoiceMap(const StyleVoiceCopy &voice, const QVector<StyleToneCopy> &tones) {
    QVariantList toneRows;
    for (const StyleToneCopy &tone : tones)
        toneRows.append(toneMap(tone));
    return {{QStringLiteral("voice"), voiceKey(voice.voice)},
            {QStringLiteral("title"), shown(voice.title)},
            {QStringLiteral("says"), shown(voice.says)},
            {QStringLiteral("appsPhrase"), shown(voice.appsPhrase)},
            {QStringLiteral("document"), voice.document},
            {QStringLiteral("exampleApp"), QString::fromUtf8(exampleApp(voice.voice))},
            {QStringLiteral("toneLabel"), shown(say(QT_TRANSLATE_NOOP("Kivi", "Tone")))},
            {QStringLiteral("toneInfo"),
             shown(say(QT_TRANSLATE_NOOP(
                 "Kivi",
                 "The extent to which Kivi restructures and rewrites what you say. Casual is the "
                 "closest to exactly what you say, whereas Formal reformats what you say the most. "
                 "The meaning stays unchanged regardless of tone.")))},
            {QStringLiteral("tones"), toneRows}};
}

} // namespace kivi::ui
