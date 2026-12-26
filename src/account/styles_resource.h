#pragma once

#include "account/resource.h"

#include <QJsonArray>

namespace kivi::account {

// Writing styles, per style and per app.
class StylesResource : public Resource {
    Q_OBJECT

public:
    using Resource::Resource;

    struct Rules {
        QJsonArray rules;
        std::optional<int> baseRevision;
        QString scope;
        QString personaSlug;
        QString bundleId;
        // Undefined when the change says nothing about exclusions.
        QJsonValue excludedRuleIds = QJsonValue::Undefined;
    };

    void setRomanize(bool enabled, Reply reply);
    void setPersonaCard(const QString &slug, const QString &card, Reply reply);
    void assignApp(const QString &bundleId, const QString &personaSlug, const QString &expectedPersonaSlug,
                   Reply reply);
    void setAppTone(const QString &bundleId, const QString &personaSlug, const QString &card, Reply reply);
    void resetApp(const QString &bundleId, Reply reply);
    void undoAppReset(const QString &bundleId, Reply reply);
    void applyAppToStyle(const QString &bundleId, Reply reply);
    void saveRules(const Rules &rules, Reply reply);

private:
    void read(const Finish &finish) override;
    void addFields(QJsonObject &event) const override;
    void forget() override;

    // Refuses a change until the styles have been read.
    bool ready(const Reply &reply) const;
    bool forgetUndo(const QString &bundleId);
    void adoptRules(const Rules &rules, const QJsonObject &response);
    Outcome rulesSaved(const Rules &rules, const QJsonObject &response);
    Outcome rulesRefused(const Rules &rules, int status, const QJsonObject &response, const Message &error);
    // A change about an app is refused when it moved on another device.
    std::function<Outcome(int, const QJsonObject &, const Message &)> unlessMoved(bool rulesToo = false);

    QJsonObject m_styles;
    QString m_undoBundleId;
    bool m_undoAvailable = false;
};

} // namespace kivi::account
