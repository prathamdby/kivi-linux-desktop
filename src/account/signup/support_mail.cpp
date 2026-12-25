#include "account/signup/support_mail.h"

#include "account/signup/errors.h"

#include <QStringList>
#include <QUrl>

namespace Kivi::Account {

namespace {

QString isoSeconds(const QDateTime &time) {
    return time.toUTC().toString(QStringLiteral("yyyy-MM-dd'T'HH:mm:ss'Z'"));
}

} // namespace

QString SupportMail::subject() {
    return tr("Kivi sign-in problem");
}

QString SupportMail::errorLine(const AuthResult &result) {
    QString line = result.errorDetail;
    if (line.isEmpty()) {
        if (!result.failureReason.isEmpty())
            line = snakeCase(result.failureReason);
        else
            line = snakeCase(presentationName(result.presentation));
    }
    if (result.statusCode > 0 && !line.contains(QStringLiteral("(HTTP ")))
        line += QStringLiteral(" (HTTP %1)").arg(result.statusCode);
    const QString presentation = snakeCase(presentationName(result.presentation));
    if (result.presentation != Presentation::Default && !line.startsWith(presentation))
        line = presentation + QStringLiteral("; ") + line;
    return line;
}

QString SupportMail::body(const SupportReport &report) {
    const AuthResult &result = report.result;
    QStringList lines;
    lines << tr("Hi Kivi team,") << QString() << tr("I can't sign in to Kivi.") << QString()
          << tr("— details for support (please keep) —")
          << tr("Kivi showed: %1").arg(report.shownMessage)
          << tr("Step: %1").arg(report.step)
          << tr("Error: %1").arg(errorLine(result));

    QString chosenRay = result.rayId;
    if (chosenRay.isEmpty() && report.hasLastResponse && !report.lastResponse.rayId.isEmpty()) {
        const qint64 age = report.lastResponse.atUtc.msecsTo(report.nowUtc);
        if (age <= rayFreshnessMs && age >= -rayClockSkewMs)
            chosenRay = report.lastResponse.rayId;
    }
    if (!chosenRay.isEmpty())
        lines << tr("Ray ID: %1").arg(chosenRay);

    if (report.hasLastResponse) {
        const ResponseTrace &trace = report.lastResponse;
        QString raySuffix;
        if (!trace.rayId.isEmpty() && trace.rayId != chosenRay)
            raySuffix = QStringLiteral(" ray ") + trace.rayId;
        QString line = tr("Last server response: HTTP %1 from %2%3 at %4");
        line = line.arg(trace.status).arg(trace.host + trace.path).arg(raySuffix).arg(isoSeconds(trace.atUtc));
        lines << line;
    }

    const QString email = report.accountEmail.trimmed();
    if (!email.isEmpty())
        lines << tr("Account email: %1").arg(email);
    lines << tr("Kivi version: %1").arg(report.appVersion)
          << tr("Linux: %1").arg(report.osVersion)
          << tr("Time (UTC): %1").arg(isoSeconds(report.nowUtc));
    return lines.join(QLatin1Char('\n'));
}

QString SupportMail::mailto(const QString &bodyText) {
    return QStringLiteral("mailto:contact@heykivi.ai?subject=")
           + QString::fromLatin1(QUrl::toPercentEncoding(subject()))
           + QStringLiteral("&body=") + QString::fromLatin1(QUrl::toPercentEncoding(bodyText));
}

} // namespace Kivi::Account
