#pragma once

#include <QString>

namespace Kivi::Account {

struct PasswordRules {
    enum class Problem {
        None,
        TooShort,
        NoNumber,
        NoMixedCase,
    };

    bool longEnough = false;
    bool hasNumber = false;
    bool hasMixedCase = false;

    bool valid() const { return longEnough && hasNumber && hasMixedCase; }
    Problem problem() const;

    static PasswordRules evaluate(const QString &password);
};

} // namespace Kivi::Account
