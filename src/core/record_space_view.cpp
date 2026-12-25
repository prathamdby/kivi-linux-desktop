#include "core/record_space_view.h"

#include <QVariantList>

#include <algorithm>
#include <limits>

namespace Kivi {
namespace {

QString firstHeard(const QString &heard) {
    return heard.section(QLatin1Char(','), 0, 0).trimmed();
}

QString lowerInvariant(const QString &text) {
    QString out = text;
    for (int i = 0; i < out.size(); ++i)
        out[i] = out[i].toLower();
    return out;
}

QVariantMap fixRow(const QString &heard, const QString &right, bool withTip, int spacing) {
    QVariantMap row;
    row.insert(QStringLiteral("heard"), heard);
    row.insert(QStringLiteral("right"), right);
    row.insert(QStringLiteral("spacing"), spacing);
    row.insert(QStringLiteral("accessibleName"), recordSpaceFixName(heard, right));
    row.insert(QStringLiteral("tip"), withTip ? recordSpaceFixTip(heard, right) : QString());
    return row;
}

QVariantList voiceBubbles() {
    return {QStringLiteral("Make this a short reply in Hindi"), QStringLiteral("Turn this into bullets")};
}

QVariantList dictionaryExamples() {
    return {fixRow(QStringLiteral("nama metro"), QStringLiteral("Namma Metro"), false, 8),
            fixRow(QStringLiteral("Riya"), QStringLiteral("Rhea"), false, 8)};
}

QVariantMap styleExample(const QString &app, const QString &name, const QString &text) {
    QVariantMap row;
    row.insert(QStringLiteral("app"), app);
    row.insert(QStringLiteral("name"), name);
    row.insert(QStringLiteral("text"), text);
    row.insert(QStringLiteral("accessibleName"), name + QStringLiteral(": ") + text);
    return row;
}

QVariantList styleExamples() {
    return {styleExample(QStringLiteral("slack.exe"), QStringLiteral("Slack"), QStringLiteral("running 5 min late")),
            styleExample(QStringLiteral("olk.exe"), QStringLiteral("Outlook"),
                         QStringLiteral("Hi Ravi, running five minutes late."))};
}

QVariantMap statMap(int count, const QString &one, const QString &many, const QString &tip) {
    const QString caption = count == 1 ? one : many;
    QVariantMap stat;
    stat.insert(QStringLiteral("value"), count);
    stat.insert(QStringLiteral("number"), recordSpaceNumber(count));
    stat.insert(QStringLiteral("caption"), caption);
    stat.insert(QStringLiteral("tip"), tip);
    stat.insert(QStringLiteral("accessibleName"), recordSpaceNumber(count) + QLatin1Char(' ') + caption);
    return stat;
}

struct PreparedWord {
    RecordSpaceWordFact fact;
    QString heard;
};

bool notAfter(const QDateTime &created, const QDateTime &now) {
    return created.isValid() && now.isValid() && created.toUTC() <= now.toUTC();
}

QVariantMap voiceCard(const RecordSpaceFacts &facts) {
    const bool everUsed = facts.usedEdit || facts.usedHey;
    const bool used = everUsed && !facts.firstDay;
    const QString keys = facts.heyKiviKeys.join(QStringLiteral(" + "));
    const QString sub = facts.heyKiviKeys.isEmpty()
                            ? QStringLiteral("Turn on the Hey Kivi key in Settings first.")
                            : QStringLiteral("Select text, press ") + keys + QStringLiteral(" and ask for changes");
    const QString howTo = (!facts.usedEdit || facts.usedHey) ? QStringLiteral("edit") : QStringLiteral("hey");
    QString accessibleName = QStringLiteral("Voice edit and Hey Kivi. Ask Kivi");
    if (used) {
        accessibleName = QStringLiteral("Voice edit and Hey Kivi. ")
                         + recordSpacePlural(facts.editsToday, QStringLiteral("voice edit"), QStringLiteral("voice edits"))
                         + QStringLiteral(" and ")
                         + recordSpacePlural(facts.asksToday, QStringLiteral("Hey Kivi ask"), QStringLiteral("Hey Kivi asks"))
                         + QStringLiteral(" today");
    }

    QVariantMap card;
    card.insert(QStringLiteral("id"), QStringLiteral("Record.Space.Voice"));
    card.insert(QStringLiteral("name"), QStringLiteral("Voice edit and Hey Kivi"));
    card.insert(QStringLiteral("accessibleName"), accessibleName);
    card.insert(QStringLiteral("used"), used);
    card.insert(QStringLiteral("headline"), used ? QString() : QStringLiteral("Ask Kivi"));
    card.insert(QStringLiteral("unit"), QString());
    card.insert(QStringLiteral("sub"), used ? QString() : sub);
    card.insert(QStringLiteral("askLabel"), used ? QStringLiteral("Ask Kivi") : QString());
    card.insert(QStringLiteral("bubbles"), voiceBubbles());
    card.insert(QStringLiteral("foot"), QStringLiteral("How it works"));
    card.insert(QStringLiteral("footIcon"), QString());
    card.insert(QStringLiteral("howToTab"), howTo);
    if (used) {
        card.insert(QStringLiteral("edits"),
                    statMap(facts.editsToday, QStringLiteral("voice edit"), QStringLiteral("voice edits"),
                            QStringLiteral("Voice edits today")));
        card.insert(QStringLiteral("asks"),
                    statMap(facts.asksToday, QStringLiteral("Hey Kivi ask"), QStringLiteral("Hey Kivi asks"),
                            QStringLiteral("Hey Kivi asks today")));
    }
    return card;
}

QVariantMap dictionaryCard(const RecordSpaceFacts &facts) {
    QVector<PreparedWord> eligible;
    if (facts.dictionaryLoaded) {
        for (const RecordSpaceWordFact &word : facts.words) {
            if (!word.dated || !notAfter(word.createdAt, facts.now))
                continue;
            eligible.append({word, firstHeard(word.heard)});
        }
    }
    const QDateTime weekAgo = facts.now.isValid() ? facts.now.addDays(-7) : QDateTime();
    QVector<PreparedWord> fresh;
    for (const PreparedWord &word : eligible) {
        if (!word.fact.learned || !weekAgo.isValid() || word.fact.createdAt.toUTC() < weekAgo.toUTC())
            continue;
        fresh.append(word);
    }
    std::stable_sort(fresh.begin(), fresh.end(), [](const PreparedWord &a, const PreparedWord &b) {
        return a.fact.createdAt.toUTC() > b.fact.createdAt.toUTC();
    });

    QVector<PreparedWord> recent;
    if (facts.dictionaryLoaded && eligible.isEmpty() && !facts.words.isEmpty()) {
        const int count = std::min(3, static_cast<int>(facts.words.size()));
        for (int i = 0; i < count; ++i)
            recent.append({facts.words.at(i), firstHeard(facts.words.at(i).heard)});
    } else {
        auto ordered = eligible;
        std::stable_sort(ordered.begin(), ordered.end(), [](const PreparedWord &a, const PreparedWord &b) {
            return a.fact.createdAt.toUTC() > b.fact.createdAt.toUTC();
        });
        const int count = std::min(3, static_cast<int>(ordered.size()));
        for (int i = 0; i < count; ++i)
            recent.append(ordered.at(i));
    }

    const int total = facts.dictionaryLoaded ? facts.words.size() : -1;
    const bool seeded = (total == 1 || total == 2 || total == 3) && fresh.isEmpty() && !recent.isEmpty();
    QString labelMode = QStringLiteral("empty");
    if (!facts.firstDay && total > 0)
        labelMode = fresh.isEmpty() ? QStringLiteral("recent") : QStringLiteral("new");

    QString accessibleName = QStringLiteral("Dictionary. Your words");
    if (labelMode == QLatin1String("new")) {
        accessibleName = QStringLiteral("Dictionary. ")
                         + recordSpacePlural(fresh.size(), QStringLiteral("new word"), QStringLiteral("new words"));
    } else if (labelMode == QLatin1String("recent")) {
        accessibleName = QStringLiteral("Dictionary. ")
                         + recordSpacePlural(total, QStringLiteral("word"), QStringLiteral("words"));
    }

    const QString visual = seeded ? QStringLiteral("seeded") : labelMode;
    QVariantMap card;
    card.insert(QStringLiteral("id"), QStringLiteral("Record.Space.Dictionary"));
    card.insert(QStringLiteral("name"), QStringLiteral("Dictionary"));
    card.insert(QStringLiteral("accessibleName"), accessibleName);
    card.insert(QStringLiteral("mode"), visual);
    card.insert(QStringLiteral("total"), facts.dictionaryLoaded ? QVariant(total) : QVariant());
    card.insert(QStringLiteral("newCount"), fresh.size());

    QVariantList chips;
    QVariantList fixes;
    QString headline;
    QString unit;
    QString sub;
    QString foot;
    QString footIcon;
    if (visual == QLatin1String("seeded")) {
        headline = QStringLiteral("Your words");
        sub = QStringLiteral("Names Kivi spells your way");
        foot = QStringLiteral("Add word");
        footIcon = QStringLiteral("plus");
        const int count = std::min(2, static_cast<int>(recent.size()));
        for (int i = 0; i < count; ++i)
            chips.append(recent.at(i).fact.text);
    } else if (visual == QLatin1String("new")) {
        headline = recordSpaceNumber(fresh.size());
        unit = fresh.size() == 1 ? QStringLiteral("new word") : QStringLiteral("new words");
        sub = QStringLiteral("Learned from your takes");
        foot = QStringLiteral("Review");
        const int count = std::min(3, static_cast<int>(fresh.size()));
        for (int i = 0; i < count; ++i)
            fixes.append(fixRow(fresh.at(i).heard, fresh.at(i).fact.text, true, 6));
    } else if (visual == QLatin1String("recent")) {
        headline = recordSpaceNumber(total);
        unit = total == 1 ? QStringLiteral("word") : QStringLiteral("words");
        sub = QStringLiteral("Recently added");
        const int count = std::min(3, static_cast<int>(recent.size()));
        for (int i = 0; i < count; ++i)
            fixes.append(fixRow(recent.at(i).heard, recent.at(i).fact.text, true, 6));
    } else {
        headline = QStringLiteral("Your words");
        sub = QStringLiteral("Kivi spells names and phrases your way");
        foot = QStringLiteral("Add word");
        footIcon = QStringLiteral("plus");
        fixes = dictionaryExamples();
    }

    card.insert(QStringLiteral("headline"), headline);
    card.insert(QStringLiteral("unit"), unit);
    card.insert(QStringLiteral("sub"), sub);
    card.insert(QStringLiteral("chips"), chips);
    card.insert(QStringLiteral("fixes"), fixes);
    card.insert(QStringLiteral("foot"), foot);
    card.insert(QStringLiteral("footIcon"), footIcon);
    return card;
}

struct StyleRow {
    QString style;
    int slot = 0;
    QStringList apps;
    int takes = 0;
};

QVariantMap stylesCard(const RecordSpaceFacts &facts) {
    QVector<StyleRow> rows;
    if (facts.stylesLoaded) {
        for (const RecordSpaceStyleFact &fact : facts.styles) {
            StyleRow row;
            row.style = fact.style;
            row.slot = fact.slot >= 0 ? fact.slot : recordSpaceSlotIndex(fact.slotName, fact.sortIndex);
            row.apps = fact.apps;
            row.takes = fact.takes;
            rows.append(row);
        }
        if (facts.spokeToday) {
            std::stable_sort(rows.begin(), rows.end(), [](const StyleRow &a, const StyleRow &b) {
                if (a.takes != b.takes)
                    return a.takes > b.takes;
                return a.slot < b.slot;
            });
        } else {
            std::stable_sort(rows.begin(), rows.end(), [](const StyleRow &a, const StyleRow &b) {
                if (a.slot != b.slot)
                    return a.slot < b.slot;
                return a.style < b.style;
            });
        }
    }

    int totalTakes = 0;
    QVector<int> takes;
    for (const StyleRow &row : rows) {
        totalTakes += row.takes;
        takes.append(row.takes);
    }
    const bool today = facts.stylesLoaded && facts.spokeToday && totalTakes > 0;
    const QVector<int> shares = recordSpacePercents(takes);
    QHash<QString, int> byStyle;
    for (int i = 0; i < rows.size(); ++i) {
        if (!byStyle.contains(rows.at(i).style) && i < shares.size())
            byStyle.insert(rows.at(i).style, shares.at(i));
    }

    QString accessibleName = QStringLiteral("Styles. Sound like you");
    if (today) {
        accessibleName = QStringLiteral("Styles. ")
                         + recordSpacePlural(rows.size(), QStringLiteral("style"), QStringLiteral("styles"))
                         + QStringLiteral(" today");
    }

    QStringList soundParts;
    const int soundCount = std::min(2, static_cast<int>(rows.size()));
    for (int i = 0; i < soundCount; ++i) {
        if (rows.at(i).apps.isEmpty())
            continue;
        const QString style = i == 0 ? rows.at(i).style : lowerInvariant(rows.at(i).style);
        soundParts.append(style + QStringLiteral(" in ")
                          + recordSpaceAppLabel(rows.at(i).apps.at(0), facts.appLabels));
    }
    const QString sound = soundParts.isEmpty() ? QStringLiteral("Kivi matches each app\u2019s tone")
                                                : soundParts.join(QStringLiteral(", "));

    QVariantMap card;
    card.insert(QStringLiteral("id"), QStringLiteral("Record.Space.Styles"));
    card.insert(QStringLiteral("name"), QStringLiteral("Styles"));
    card.insert(QStringLiteral("accessibleName"), accessibleName);
    card.insert(QStringLiteral("today"), today);
    card.insert(QStringLiteral("loaded"), facts.stylesLoaded);
    card.insert(QStringLiteral("totalTakes"), totalTakes);

    QVariantList legend;
    QVariantMap bar;
    QVariantList examples;
    QString headline = QStringLiteral("Sound like you");
    QString unit;
    QString sub = QStringLiteral("Same words, the right tone for each app");
    QString foot = QStringLiteral("Choose styles");
    if (today) {
        headline = recordSpaceNumber(rows.size());
        unit = rows.size() == 1 ? QStringLiteral("style today") : QStringLiteral("styles today");
        sub = QStringLiteral("Kivi matched each app\u2019s tone");
        foot.clear();
    } else if (!rows.isEmpty()) {
        sub = sound;
    } else {
        examples = styleExamples();
    }

    if (today || !rows.isEmpty()) {
        const int legendLimit = today ? 5 : 3;
        const int iconLimit = today ? 4 : 3;
        QStringList barNames;
        QVariantList segments;
        for (int i = 0; i < rows.size(); ++i) {
            const int percent = byStyle.value(rows.at(i).style, 0);
            QVariantMap segment;
            segment.insert(QStringLiteral("style"), rows.at(i).style);
            segment.insert(QStringLiteral("slot"), rows.at(i).slot);
            segment.insert(QStringLiteral("takes"), rows.at(i).takes);
            segment.insert(QStringLiteral("percent"), percent);
            segment.insert(QStringLiteral("color"), recordSpaceStyleColor(rows.at(i).slot, facts.night));
            segment.insert(QStringLiteral("tooltip"),
                           rows.at(i).style + QStringLiteral(": ")
                               + recordSpacePlural(rows.at(i).takes, QStringLiteral("take"), QStringLiteral("takes")));
            segment.insert(QStringLiteral("radiusLeft"), i == 0 ? 5 : 2);
            segment.insert(QStringLiteral("radiusRight"), i == rows.size() - 1 ? 5 : 2);
            segments.append(segment);
            barNames.append(rows.at(i).style + QLatin1Char(' ') + QString::number(percent) + QLatin1Char('%'));
            if (i >= legendLimit)
                continue;
            QVariantMap item;
            item.insert(QStringLiteral("style"), rows.at(i).style);
            item.insert(QStringLiteral("slot"), rows.at(i).slot);
            item.insert(QStringLiteral("color"), recordSpaceStyleColor(rows.at(i).slot, facts.night));
            item.insert(QStringLiteral("takes"), rows.at(i).takes);
            if (today) {
                item.insert(QStringLiteral("percent"), percent);
                item.insert(QStringLiteral("percentLabel"), QString::number(percent) + QLatin1Char('%'));
                item.insert(QStringLiteral("accessibleName"),
                            rows.at(i).style + QStringLiteral(", ") + QString::number(percent) + QLatin1Char('%'));
            } else {
                item.insert(QStringLiteral("percent"), QVariant());
                item.insert(QStringLiteral("percentLabel"), QString());
                item.insert(QStringLiteral("accessibleName"), rows.at(i).style);
            }
            QVariantList apps;
            const int icons = std::min(iconLimit, static_cast<int>(rows.at(i).apps.size()));
            for (int a = 0; a < icons; ++a) {
                QVariantMap app;
                app.insert(QStringLiteral("key"), rows.at(i).apps.at(a));
                app.insert(QStringLiteral("label"), recordSpaceAppLabel(rows.at(i).apps.at(a), facts.appLabels));
                apps.append(app);
            }
            item.insert(QStringLiteral("apps"), apps);
            legend.append(item);
        }
        bar.insert(QStringLiteral("accessibleName"), barNames.join(QStringLiteral(", ")));
        bar.insert(QStringLiteral("segments"), segments);
    }

    card.insert(QStringLiteral("headline"), headline);
    card.insert(QStringLiteral("unit"), unit);
    card.insert(QStringLiteral("sub"), sub);
    card.insert(QStringLiteral("soundLine"), sound);
    card.insert(QStringLiteral("examples"), examples);
    card.insert(QStringLiteral("bar"), bar);
    card.insert(QStringLiteral("legend"), legend);
    card.insert(QStringLiteral("foot"), foot);
    card.insert(QStringLiteral("footIcon"), QString());
    return card;
}

} // namespace

QString recordSpaceNumber(qint64 value) {
    if (value < 0) {
        if (value == std::numeric_limits<qint64>::min())
            return QStringLiteral("-9223372036854775808");
        return QLatin1Char('-') + recordSpaceNumber(-value);
    }
    const QString digits = QString::number(value);
    if (digits.size() <= 3)
        return digits;
    QString grouped;
    const int head = static_cast<int>((digits.size() - 3) % 2);
    int index = 0;
    if (head != 0) {
        grouped += digits.left(head);
        index = head;
    }
    while (index < digits.size() - 3) {
        if (!grouped.isEmpty())
            grouped += QLatin1Char(',');
        grouped += digits.mid(index, 2);
        index += 2;
    }
    grouped += QLatin1Char(',');
    grouped += digits.right(3);
    return grouped;
}

QString recordSpacePlural(qint64 value, const QString &one, const QString &many) {
    return recordSpaceNumber(value) + QLatin1Char(' ') + (value == 1 ? one : many);
}

QStringList recordSpaceSlotOrder() {
    return {QStringLiteral("Work Messaging"), QStringLiteral("Email"), QStringLiteral("Personal Messaging"),
            QStringLiteral("Other Apps"), QStringLiteral("Developer")};
}

int recordSpaceSlotIndex(const QString &slotName, int sortIndex) {
    const int index = recordSpaceSlotOrder().indexOf(slotName);
    if (index >= 0)
        return index;
    return recordSpaceSlotOrder().size() + sortIndex;
}

QVector<int> recordSpacePercents(const QVector<int> &takes) {
    qint64 total = 0;
    for (int take : takes)
        total += take;
    if (total <= 0)
        return {};
    QVector<int> base;
    QVector<int> left;
    base.reserve(takes.size());
    int sum = 0;
    for (int take : takes) {
        const qint64 scaled = static_cast<qint64>(take) * 100;
        base.append(static_cast<int>(scaled / total));
        left.append(static_cast<int>(scaled % total));
        sum += base.last();
    }
    QVector<int> order(takes.size());
    for (int i = 0; i < order.size(); ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        if (left.at(a) != left.at(b))
            return left.at(a) > left.at(b);
        return a < b;
    });
    const int need = 100 - sum;
    for (int i = 0; i < need && i < order.size(); ++i)
        ++base[order.at(i)];
    return base;
}

QString recordSpaceStyleColor(int slot, bool night) {
    switch (slot) {
    case 0:
        return QStringLiteral("#30BCED");
    case 1:
        return QStringLiteral("#FCE57A");
    case 2:
        return QStringLiteral("#FF7A59");
    case 4:
        return night ? QStringLiteral("#B9A2F2") : QStringLiteral("#5B3E9E");
    default:
        return night ? QStringLiteral("#6FD0C6") : QStringLiteral("#1F6F6A");
    }
}

QString recordSpaceAppLabel(const QString &appKey, const QHash<QString, QString> &labels) {
    const auto known = labels.constFind(appKey);
    if (known != labels.constEnd() && !known->trimmed().isEmpty())
        return known->trimmed();
    QString text = appKey.trimmed();
    if (text.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive))
        text.chop(4);
    else if (text.contains(QLatin1Char('.')))
        text = text.mid(text.lastIndexOf(QLatin1Char('.')) + 1);
    if (text.isEmpty())
        return appKey;
    text[0] = text[0].toUpper();
    return text;
}

QString recordSpaceFixName(const QString &heard, const QString &right) {
    if (heard.isEmpty())
        return right;
    return QStringLiteral("Kivi heard ") + heard + QStringLiteral(" and now writes ") + right;
}

QString recordSpaceFixTip(const QString &heard, const QString &right) {
    if (heard.isEmpty())
        return QStringLiteral("Kivi learned ") + right + QStringLiteral(" from your takes");
    return QStringLiteral("Kivi heard \u201c") + heard + QStringLiteral("\u201d and now writes ") + right;
}

QVariantMap recordSpaceView(const RecordSpaceFacts &facts) {
    QVariantMap view;
    view.insert(QStringLiteral("heading"), QStringLiteral("Your space"));
    view.insert(QStringLiteral("rowMinWidth"), 720);
    view.insert(QStringLiteral("voice"), voiceCard(facts));
    view.insert(QStringLiteral("dictionary"), dictionaryCard(facts));
    view.insert(QStringLiteral("styles"), stylesCard(facts));
    return view;
}

} // namespace Kivi
