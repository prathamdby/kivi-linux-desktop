#pragma once

#include "core/types.h"

#include <QString>
#include <QVector>

namespace kivi::ui {

struct RuleRange {
    int start = 0;
    int length = 0;
};

enum class RuleRefusal { None, Unsafe, NotARule };

// Which parts of a rule the server refused, as ranges into the rule text.
// serverDetail is the body of the refused save.
class RuleMarks {
public:
    // Named unsafe parts win over a not-a-rule code.
    static RuleRefusal refusal(const QString &serverDetail);
    static QVector<RuleRange> refused(const QString &rule, const QString &serverDetail);
    // The marked words, for someone who can't see the marks.
    static Message help(const QString &rule, const QString &serverDetail);

private:
    RuleMarks() = delete;
};

} // namespace kivi::ui
