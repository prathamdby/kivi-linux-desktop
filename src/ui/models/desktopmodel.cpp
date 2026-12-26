#include "ui/models/desktopmodel.h"

#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>

namespace kivi::ui {

DesktopModel::DesktopModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("desktop"))
            applyJobs(payload.value(QStringLiteral("jobs")).toArray());
    });
}

bool DesktopModel::needsAccess() const {
    return std::any_of(m_jobs.begin(), m_jobs.end(), [](const QVariant &job) {
        return !job.toMap().value(QStringLiteral("ok")).toBool();
    });
}

void DesktopModel::requestAccess() {
    QString offline;
    if (unavailable(offline)) {
        reportNotice(offline);
        return;
    }
    request(QStringLiteral("desktop_request_access"), {},
            [this](bool ok, const QJsonObject &, const Message &error) {
                if (!ok)
                    reportNotice(error.raw);
            });
}

void DesktopModel::applyJobs(const QJsonArray &jobs) {
    m_jobs.clear();
    for (const QJsonValue &value : jobs) {
        const QJsonObject job = value.toObject();
        const QStringList bindings = job.value(QStringLiteral("bindings")).toVariant().toStringList();
        m_jobs.append(QVariantMap{{QStringLiteral("ok"), job.value(QStringLiteral("ok")).toBool()},
                                  {QStringLiteral("detail"), errorText(job, QStringLiteral("detail"))},
                                  {QStringLiteral("bindings"), bindings.join(QLatin1Char('\n'))}});
    }
    emit changed();
}

} // namespace kivi::ui
