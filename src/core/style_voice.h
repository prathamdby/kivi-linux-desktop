#pragma once

#include <QString>

namespace Kivi {

// The five voices of the Styles page (Windows SXVoices). A voice is named
// "developer", "work", "personal", "email" or "other"; the first four are also
// the suggestion groups.
QString styleVoice(const QString &personaDisplayName, bool isGlobal);
QString styleVoiceTitle(const QString &voice);

} // namespace Kivi
