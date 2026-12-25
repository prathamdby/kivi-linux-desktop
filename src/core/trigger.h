#pragma once

#include <QString>

// What counts as a voice send trigger phrase; settings and the take both ask.
namespace Kivi {

constexpr int kVoiceSendTriggerMaxCodePoints = 64;

QString collapseWhitespace(const QString &text);

// Trims, collapses whitespace, and strips surrounding punctuation. Returns a
// normalized phrase that may be empty when the input has no word content.
QString normalizeVoiceSendTrigger(const QString &value);

// Requires 1 to 64 code points and at least one letter or number.
bool isValidVoiceSendTrigger(const QString &value);

} // namespace Kivi
