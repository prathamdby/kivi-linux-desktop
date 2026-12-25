#pragma once

#include <QDateTime>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

namespace Kivi {

struct RecordSpaceWordFact {
    QString id;
    QString text;
    QString heard;
    bool learned = false;
    QDateTime createdAt;
    bool dated = false;
};

struct RecordSpaceStyleFact {
    QString style;
    QString slotName;
    int slot = -1;
    int sortIndex = 0;
    QStringList apps;
    int takes = 0;
};

struct RecordSpaceFacts {
    int editsToday = 0;
    int asksToday = 0;
    bool usedEdit = false;
    bool usedHey = false;
    bool firstDay = false;
    QStringList heyKiviKeys;

    bool dictionaryLoaded = true;
    QVector<RecordSpaceWordFact> words;
    QDateTime now;

    bool stylesLoaded = false;
    bool spokeToday = false;
    QVector<RecordSpaceStyleFact> styles;
    QHash<QString, QString> appLabels;
    bool night = true;
};

QString recordSpaceNumber(qint64 value);
QString recordSpacePlural(qint64 value, const QString &one, const QString &many);
QStringList recordSpaceSlotOrder();
int recordSpaceSlotIndex(const QString &slotName, int sortIndex = 0);
QVector<int> recordSpacePercents(const QVector<int> &takes);
QString recordSpaceStyleColor(int slot, bool night);
QString recordSpaceAppLabel(const QString &appKey, const QHash<QString, QString> &labels);
QString recordSpaceFixName(const QString &heard, const QString &right);
QString recordSpaceFixTip(const QString &heard, const QString &right);
QVariantMap recordSpaceView(const RecordSpaceFacts &facts);

} // namespace Kivi
