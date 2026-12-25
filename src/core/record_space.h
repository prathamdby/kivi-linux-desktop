#pragma once

#include "core/record_recent.h"

#include <QDateTime>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <functional>
#include <optional>
#include <utility>

namespace Kivi {

struct RecordHowToKeys {
    QStringList kivi;
    QStringList heyKivi;
};

struct RecordTakeStyle {
    QString takeId;
    QString appKey;
    QString personaSlug;
    QString preset;
    QDateTime createdAtUtc;
};

struct RecordMemoryAlias {
    QString heardForm;
    QString aliasSource;
    QString state = QStringLiteral("active");
};

struct RecordMemoryNode {
    QString id;
    QString canonicalWords;
    QString state = QStringLiteral("active");
    QString origin = QStringLiteral("unknown");
    QString createdAt;
    QVector<RecordMemoryAlias> aliases;
    QVector<RecordMemoryNode> children;
};

struct RecordMemoryTree {
    RecordMemoryNode node;
    QVector<RecordMemoryAlias> aliases;
    QVector<RecordMemoryTree> children;
};

struct RecordMemoryForest {
    QVector<RecordMemoryTree> trees;

    static RecordMemoryForest fromJson(const QJsonObject &forest);
};

struct RecordStylesPersona {
    QString slug;
    QString displayName;
    bool isGlobal = false;
    int sortIndex = 0;
    QString activeCard = QStringLiteral("standard");
};

struct RecordStylesApp {
    QString bundleId;
    QString name;
    QString personaSlug = QStringLiteral("global");
    QString placement = QStringLiteral("assigned");
    qint64 useCount = 0;
    QString overrideCard;
};

struct RecordStylesSnapshot {
    QVector<RecordStylesPersona> personas;
    QVector<RecordStylesApp> apps;

    static RecordStylesSnapshot fromJson(const QJsonObject &snapshot);
    const RecordStylesPersona *persona(const QString &slug) const;
    const RecordStylesApp *app(const QString &bundleId) const;
    static QString normalizedSlug(const QString &raw);
    static QString normalizedCard(const QString &raw);
};

struct RecordSpaceVoice {
    int edits = 0;
    int asks = 0;
    bool usedEdit = false;
    bool usedHey = false;

    bool everUsed() const;
    QString howToTab() const;

    static RecordSpaceVoice none();
};

struct RecordSpaceWord {
    QString key;
    QString text;
    QString heard;
    bool learned = false;
    std::optional<QDateTime> createdAtUtc;

    QString id() const;
};

struct RecordSpaceWords {
    std::optional<int> total;
    QVector<RecordSpaceWord> newWords;
    QVector<RecordSpaceWord> recentWords;

    static RecordSpaceWords notLoaded();
};

struct RecordSpaceStyleRow {
    QString style;
    int slot = 0;
    QStringList apps;
    QStringList appNames;
    int takes = 0;

    QString id() const { return style; }
};

struct RecordSpaceStyles {
    bool loaded = false;
    bool spokeToday = false;
    QVector<RecordSpaceStyleRow> rows;

    int totalTakes() const;
    QMap<QString, int> percents() const;

    static RecordSpaceStyles notLoaded();
};

struct RecordSpaceCopy {
    enum class DictionaryMode { Empty, New, Recent };

    struct StyleExample {
        QString app;
        QString name;
        QString text;
    };

    static QStringList voiceAsks();
    static QVector<QPair<QString, QString>> dictionaryExamples();
    static QVector<StyleExample> stylesExamples();
    static QString voiceFirstLine(const RecordHowToKeys &keys);
    static QString voiceLabel(const RecordSpaceVoice &voice);
    static bool isSeeded(const RecordSpaceWords &words);
    static DictionaryMode mode(const RecordSpaceWords &words, bool firstDay);
    static QString dictionaryLabel(const RecordSpaceWords &words, bool firstDay);
    static QString fixTip(const QString &heard, const QString &word);
    static QString fixAccessibleName(const QString &heard, const QString &right);
    static QString firstHeard(const RecordSpaceWord &word);
    static bool stylesToday(const RecordSpaceStyles &styles);
    static QString stylesLabel(const RecordSpaceStyles &styles);
    static QString soundLine(const RecordSpaceStyles &styles,
                             const std::function<QString(const QString &)> &appLabel);
};

struct RecordSpaceBuilder {
    static QStringList slotOrder();
    static RecordSpaceVoice voice(const QVector<RecordHistoryTake> &takes,
                                  const RecordHomeConversations &conversations,
                                  const QDateTime &nowLocal);
    static std::optional<QDateTime> parseDate(const QString &raw);
    static QVector<RecordSpaceWord> words(const RecordMemoryForest &forest);
    static RecordSpaceWords dictionary(const QVector<RecordSpaceWord> &words, const QDateTime &now);
    static RecordSpaceStyles styles(const std::optional<RecordStylesSnapshot> &snapshot,
                                    const QVector<RecordTakeStyle> &tracked);
    static RecordSpaceStyles styles(const RecordStylesSnapshot &snapshot,
                                    const QVector<RecordTakeStyle> &tracked);
    static QString appLabel(const RecordStylesSnapshot *snapshot, const QString &key);
    static QString fallbackAppLabel(const QString &key);
    static QString canonicalPersonaName(const QString &scopeName, bool isGlobal);
    static QString styleTitleFor(const QString &canonicalPersona, const QString &card);
    static QString slotColorKey(int slot);
    static int slotOf(const QString &canonical, const RecordStylesPersona *persona);

    static QVariantMap voiceView(const RecordSpaceVoice &voice, const RecordHowToKeys &keys, bool firstDay);
    static QVariantMap dictionaryView(const RecordSpaceWords &words, bool firstDay);
    static QVariantMap stylesView(const RecordSpaceStyles &styles);
    static QVariantMap voiceCard(const QVector<RecordHistoryTake> &takes,
                                 const RecordHomeConversations &conversations,
                                 const QDateTime &nowLocal,
                                 const RecordHowToKeys &keys,
                                 bool firstDay);
    static QVariantMap dictionaryCard(const QVector<RecordSpaceWord> &words,
                                      const QDateTime &now,
                                      bool firstDay);
    static QVariantMap stylesCard(const std::optional<RecordStylesSnapshot> &snapshot,
                                  const QVector<RecordTakeStyle> &tracked);
};

} // namespace Kivi
