#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace Kivi {

struct DictionaryCategoryInfo {
    QString wire;
    QString label;
    QString about;
};

const QVector<DictionaryCategoryInfo> &dictionaryCategoryInfo();
QString dictionaryCategoryLabel(const QString &wire);
QString dictionaryCategoryAbout(const QString &wire);
QStringList storedDictionaryCategories(const QStringList &categories);
QStringList normalizedDictionaryCategories(const QStringList &categories);

QString foldDictionaryText(const QString &text);
bool dictionaryMetadataAvailable(const QJsonObject &forest);

struct DictionaryItem {
    QString id;
    QString term;
    QString note;
    QStringList forms;
    QStringList categories;
    QString origin;
    bool readOnly = false;
    int usage = 0;
    QDateTime addedAt;
    bool imported = false;
    bool labelsEditable = true;
    QString search;
    QStringList scopeNames;

    QString leadCategory() const;
    bool learned() const { return origin == QLatin1String("kivi"); }
    bool taught() const { return origin == QLatin1String("manual"); }
    QStringList categoryLabels() const;
    QString spokenLabel() const;
    static DictionaryItem fromVariantMap(const QVariantMap &map);
};

QVector<DictionaryItem> dictionaryItems(const QJsonObject &forest, const QStringList &importedIds = {});

struct DictionaryOrderInfo {
    QString id;
    QString title;
    bool needsMetadata = false;
};
const QVector<DictionaryOrderInfo> &dictionaryOrders();
QString dictionaryOrderTitle(const QString &order);
bool dictionaryOrderNeedsMetadata(const QString &order);
QString effectiveDictionaryOrder(const QString &requested, bool metadataAvailable);

struct DictionaryFilter {
    QString query;
    QStringList categories;
    QString order = QStringLiteral("recent");
    bool metadataAvailable = true;
};

struct DictionaryFilterResult {
    QVector<DictionaryItem> rows;
    QHash<QString, int> categoryCounts;
    int all = 0;
};

DictionaryFilterResult applyDictionaryFilter(const QVector<DictionaryItem> &items, const DictionaryFilter &filter);

struct DictionaryEmptyState {
    bool visible = false;
    QString title;
    QString subtitle;
    QString actionLabel;
    QString action;
};
DictionaryEmptyState dictionaryEmptyState(const QString &query, bool categoryFilterActive, int visibleRows);

struct DictionaryRowView {
    QString id;
    QString term;
    QString leadCategory;
    QString leadLabel;
    QString categoriesTooltip;
    QStringList chips;
    int overflow = 0;
    bool learned = false;
    bool readOnly = false;
    bool imported = false;
    QString spokenLabel;
    QString helpText;
    QString accessibleName;
};
DictionaryRowView dictionaryRowView(const DictionaryItem &item);

QStringList dictionaryCategoryMenu();

} // namespace Kivi
