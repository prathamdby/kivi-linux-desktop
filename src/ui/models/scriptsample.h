#pragma once

#include "core/types.h"

#include <QString>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

enum class ScriptChoice { Native, Roman };

struct ScriptSample {
    QString language;
    QString nativeText;
    QString romanText;
    QString shown;
};

// The Native and Roman samples, and the sentences about the choice.
class ScriptSamples {
public:
    static Message info();
    static QVector<ScriptSample> all(ScriptChoice choice);
    // One language at random, for one visit to the page.
    static ScriptSample pick(ScriptChoice choice);
    static QString sample(const ScriptSample &sample, ScriptChoice choice);
    // Said once the choice is saved.
    static Message switched(const ScriptSample &sample, ScriptChoice choice);
    static QString switchFailed(ScriptChoice asked, int status, const QString &serverText, bool offline = false);

private:
    ScriptSamples() = delete;
};

QVariantMap scriptSampleMap(const ScriptSample &sample, const Message &info);

} // namespace kivi::ui
