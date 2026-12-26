#pragma once

#include "ui/models/stylerulerows.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>
#include <QVariantList>

namespace kivi::ui {

// One place's rules. A snapshot comes in. A save request goes out. This does not talk to the service.
class StyleRulesModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList rules READ rules NOTIFY changed)
    Q_PROPERTY(QString draft READ draft WRITE setDraft NOTIFY changed)
    Q_PROPERTY(bool canSave READ canSave NOTIFY changed)
    Q_PROPERTY(QString note READ note NOTIFY changed)
    Q_PROPERTY(QVariantList suggestions READ suggestions NOTIFY changed)
    Q_PROPERTY(QVariantMap list READ list NOTIFY changed)
    Q_PROPERTY(QVariantMap editor READ editor NOTIFY changed)
    Q_PROPERTY(QVariantMap inherited READ inherited NOTIFY changed)

public:
    explicit StyleRulesModel(QObject *parent = nullptr);

    QVariantList rules() const;
    QString draft() const { return m_draft ? m_draft->rule.text : QString(); }
    void setDraft(const QString &text);
    bool canSave() const;
    QString note() const;
    QVariantList suggestions() const;
    QVariantMap list() const;
    QVariantMap editor() const;
    QVariantMap inherited() const;

    // An empty snapshot forgets everything. fresh is false for a copy that can't be
    // written over. installedName is the desktop's name for an app.
    void setSnapshot(const QJsonObject &snapshot, const QString &scope, const QString &scopeId, bool fresh = true,
                     const QString &installedName = {});

    Q_INVOKABLE void beginDraft(const QString &ruleId = {});
    Q_INVOKABLE void discardDraft();
    Q_INVOKABLE void save();
    Q_INVOKABLE void askDelete(const QString &id);
    Q_INVOKABLE void cancelDelete();
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void useSuggestion(const QString &id);
    // On an app: switch one of the voice's or the global rules off or back on.
    Q_INVOKABLE void setInherited(const QString &ruleId, bool on);

    // Call right before a queued request leaves. False drops it: the rules changed while it waited.
    bool confirmSend();
    void saveSucceeded(const QJsonObject &response);
    void saveFailed(int status, const QString &body = {}, bool offline = false);

signals:
    void changed();
    // excludedRuleIds is undefined when the change says nothing about them.
    void saveRequested(const QString &scope, const QString &scopeId, const QJsonArray &rules, int revision,
                       const QJsonValue &excludedRuleIds);
    void refreshNeeded();

private:
    struct Draft {
        QString ruleId; // empty for a new rule
        StyleRuleDraft rule;
        int openedRevision = 0;
        std::optional<QString> changedElsewhere;
    };

    struct Pending {
        QVector<StyleRule> saved; // the list as it was when this was asked for
        QJsonArray inputs;
        std::optional<Draft> sent; // set when the editor asked
        QString deletedId;
        QString toggledId;
        QString suggestionId;
        std::optional<QStringList> excluded;
    };

    QVector<StyleRule> listed() const { return m_place.rules.value_or(QVector<StyleRule>()); }
    bool canWrite() const { return m_fresh && m_place.hasRecords && m_place.rules.has_value(); }
    void forget();
    Message refusal(const Pending &pending) const;
    bool send(Pending pending, int revision);
    void say(const RuleLine &line, bool toEditor);
    void rebaseDraft(int revision);
    void markDraft(const QJsonObject &body, const QString &text);
    void finish(bool saved);

    StylePlace m_place;
    bool m_fresh = false;
    std::optional<Draft> m_draft;
    std::optional<Pending> m_pending;
    RuleLine m_editorLine;
    RuleLine m_listLine;
    QString m_confirmingId;
    QHash<QString, Message> m_toggleErrors;
};

} // namespace kivi::ui
