#pragma once

#include "core/types.h"
#include "desktop/style_apps.h"
#include "ui/models/styleapprecords.h"
#include "ui/models/stylepins.h"
#include "ui/models/stylevoices.h"

#include <QList>
#include <QString>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

struct StyleAppRow {
    QString id;
    QString name;
    QString icon;
    bool added = false;
    StyleVoice voice = StyleVoice::Other;
    StyleTone tone = StyleTone::Balanced;
    Message toneName;
    Message caption;
    Message action; // empty when the row has no button
    bool move = false; // adding it takes it from another style
};

struct StyleAppSplit {
    QVector<StyleAppRow> added;
    QVector<StyleAppRow> other;
};

// The added and other apps of a voice, after search.
class StyleAppList {
public:
    // One row per app: the style's own apps, most used first, then the rest by name.
    static QVector<StyleAppRow> rows(const StyleAppRecords &records,
                                     const QList<kivi::desktop::StyleInstalledApp> &installed, const StylePins &pins,
                                     const QString &slug);
    static StyleAppSplit split(StyleVoice voice, const QVector<StyleAppRow> &apps, const QString &query);

private:
    StyleAppList() = delete;
};

QVariantMap styleAppRowMap(const StyleAppRow &row);

QString styleVoiceKey(StyleVoice voice);
QString styleVoiceTitle(StyleVoice voice);
// The voice's name as it reads inside a sentence.
QString styleVoiceInSentence(StyleVoice voice);
Message styleInVoice(const QString &voiceName);
QString styleBackName(StyleVoice voice); // the way back from an app's card or the Apps panel
StyleTone styleToneOfCard(const QString &card);
QString styleToneKey(StyleTone tone);
// The server card for a tone or card name; empty for any other text.
QString styleCardForTone(const QString &tone);

} // namespace kivi::ui
