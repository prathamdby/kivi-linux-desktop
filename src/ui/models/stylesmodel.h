#pragma once

#include "ui/models/model.h"

#include <QVariantList>

namespace kivi::ui {

class StylesModel : public Model {
    Q_OBJECT
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool romanize READ romanize NOTIFY changed)
    Q_PROPERTY(QVariantList personas READ personas NOTIFY changed)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)
    Q_PROPERTY(QVariantList everywhereRules READ everywhereRules NOTIFY changed)
    Q_PROPERTY(int everywhereRulesRevision READ everywhereRulesRevision NOTIFY changed)
    Q_PROPERTY(QString undoResetBundleId READ undoResetBundleId NOTIFY changed)
    Q_PROPERTY(bool undoResetAvailable READ undoResetAvailable NOTIFY changed)

public:
    explicit StylesModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    bool loaded() const { return m_loaded; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    bool romanize() const { return m_romanize; }
    QVariantList personas() const { return m_personas; }
    QVariantList apps() const { return m_apps; }
    QVariantList everywhereRules() const { return m_everywhereRules; }
    int everywhereRulesRevision() const { return m_everywhereRulesRevision; }
    QString undoResetBundleId() const { return m_undoResetBundleId; }
    bool undoResetAvailable() const { return m_undoResetAvailable; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setRomanize(bool enabled);
    Q_INVOKABLE void setPersonaCard(const QString &slug, const QString &card);
    Q_INVOKABLE void assignApp(const QString &bundleId, const QString &personaSlug,
                               const QString &expectedPersonaSlug);
    Q_INVOKABLE void setAppTone(const QString &bundleId, const QString &personaSlug, const QString &card);
    Q_INVOKABLE void resetApp(const QString &bundleId);
    Q_INVOKABLE void undoAppReset(const QString &bundleId);
    Q_INVOKABLE void applyAppToStyle(const QString &bundleId);
    Q_INVOKABLE void addRule(const QString &text);
    Q_INVOKABLE void removeRule(const QString &id);
    Q_INVOKABLE void addScopedRule(const QString &scope, const QString &scopeId, const QString &text);
    Q_INVOKABLE void removeScopedRule(const QString &scope, const QString &scopeId, const QString &id);
    Q_INVOKABLE void setInheritedRule(const QString &bundleId, const QString &ruleId, bool enabled);

signals:
    void changed();

private:
    void applyEvent(const QJsonObject &payload);
    bool prepareMutation();
    void mutation(const QString &command, const QJsonObject &params);
    bool styleRuleScopeState(const QString &scope, const QString &scopeId, QVariantList *rules,
                             int *revision) const;
    QJsonArray styleRuleInputsFrom(const QVariantList &rules) const;
    void saveStyleRules(const QString &scope, const QString &scopeId, const QJsonArray &rules, int revision,
                        const QJsonValue &excludedRuleIds = QJsonValue());

    bool m_loaded = false;
    bool m_loading = false;
    QString m_error;
    bool m_romanize = true;
    QVariantList m_personas;
    QVariantList m_apps;
    QVariantList m_everywhereRules;
    int m_everywhereRulesRevision = 0;
    QString m_undoResetBundleId;
    bool m_undoResetAvailable = false;
};

} // namespace kivi::ui
