#pragma once

#include "account/signup/auth_result.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QString>

namespace Kivi::Account {

struct SupportReport {
    AuthResult result;
    QString shownMessage;
    QString step;
    QString accountEmail;
    bool hasLastResponse = false;
    ResponseTrace lastResponse;
    QString appVersion;
    QString osVersion;
    QDateTime nowUtc;
};

class SupportMail {
    Q_DECLARE_TR_FUNCTIONS(SupportMail)

public:
    static constexpr int rayFreshnessMs = 60000;
    static constexpr int rayClockSkewMs = 5000;

    static QString subject();
    static QString errorLine(const AuthResult &result);
    static QString body(const SupportReport &report);
    static QString mailto(const QString &bodyText);
};

} // namespace Kivi::Account
