#pragma once

#include "core/types.h"

#include <QJsonObject>
#include <QString>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

enum class StyleVoice { Personal, Work, Email, Developer, Other };
enum class StyleTone { Casual, Balanced, Formal };

struct StyleVoiceCopy {
    StyleVoice voice = StyleVoice::Other;
    Message title;
    Message says;
    Message appsPhrase;
    bool document = false;
};

struct StyleToneCopy {
    StyleTone tone = StyleTone::Balanced;
    Message name;
    Message description;
    Message example;
};

// The five voices, the three tones, and their names, descriptions and examples.
class StyleVoices {
public:
    static StyleVoice fromName(const QString &canonicalName);
    // A persona as the snapshot describes it. The global one is Other whatever its name.
    static StyleVoice ofPersona(const QJsonObject &persona);
    // The persona every app starts in.
    static bool isGlobal(const QJsonObject &persona);
    static StyleVoiceCopy copy(StyleVoice voice);
    static QVector<StyleToneCopy> tones(StyleVoice voice);
    static QVector<StyleVoice> all();

private:
    StyleVoices() = delete;
};

QVariantMap styleVoiceMap(const StyleVoiceCopy &voice, const QVector<StyleToneCopy> &tones);

} // namespace kivi::ui
