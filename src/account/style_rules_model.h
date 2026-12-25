#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

#include <optional>

namespace Kivi {

struct StyleRule {
    QString id;
    QString text;
    QString suggestionId;
    QString origin;
    bool listed = true; // applied and not not_applied
    QJsonArray dropped;
};

// The custom rules of one place: everywhere, one persona (voice) or one app.
// Follows Windows StylesV3Store: draft, add, delete and inherited toggle, with
// its local checks and the copy for every way a save can fail.
//
// Feed it each snapshot with load(). When saveRequested fires, send the body as
// PUT v2/persona-styles/rules (after confirmSend() if writes are queued), then
// report back with saveSucceeded() or saveFailed(). refreshNeeded asks for a
// new GET v2/persona-styles.
class StyleRulesModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)

public:
    // scope is "everywhere", "persona" or "app"; target is the persona slug or
    // the app's bundle id. suggestionGroup and suggestionLimit (-1: all) pick
    // the suggestions offered; Windows offers 3 on a voice card, all of the
    // global ones, and none on an app card.
    StyleRulesModel(const QString &scope, const QString &target = QString(),
                    const QString &suggestionGroup = QString(), int suggestionLimit = 3,
                    QObject *parent = nullptr);

    // fresh is false for a cached snapshot, which cannot be written over.
    void load(const QJsonObject &snapshot, bool fresh);

    // Everything the rules list and its suggestion cards show: {count, readable,
    // rules: [{id, text, title, warning}], draft, saving, locked, atLimit,
    // canAdd, listMessage, listMessageIsError, suggestions, addingSuggestion,
    // canAddSuggestion, voiceRules, globalRules, canToggleInherited}.
    // draft is empty without one, else {ruleId (empty for a new rule), text,
    // canSave, message, messageIsError, changedElsewhere, unsafeRanges,
    // notRuleRanges, help}; ranges are {start, length} in UTF-16 units.
    QVariantMap state() const;

    Q_INVOKABLE void beginDraft(const QString &ruleId = QString());
    Q_INVOKABLE void updateDraft(const QString &text);
    Q_INVOKABLE void discardDraft();
    Q_INVOKABLE void saveDraft();
    Q_INVOKABLE void addSuggestion(const QString &suggestionId);
    Q_INVOKABLE void deleteRule(const QString &ruleId);
    // App scope: switch one of the voice's or the global rules off or back on.
    Q_INVOKABLE void setInheritedRule(const QString &ruleId, bool on);

    // Call right before transmitting a queued request. False drops it because
    // the rules changed while it waited.
    bool confirmSend();
    void saveSucceeded(const QJsonObject &response);
    // status 0 means no response arrived; offline then tells why.
    void saveFailed(int status, const QByteArray &body = QByteArray(), bool offline = false);

signals:
    void changed();
    void saveRequested(const QJsonObject &body);
    void refreshNeeded();

private:
    struct Draft {
        QString ruleId; // empty for a new rule
        QString text;
        QString originalText;
        qint64 openedRevision = 0;
        QString refusal; // "unsafe", "not_a_rule" or empty
        QJsonArray parts;
        std::optional<QString> changedElsewhere;
    };

    struct Pending {
        QJsonArray inputs;
        QList<StyleRule> saved;
        bool fromDraft = false;
        Draft sent;
        QString deletedRuleId;
        QString toggledRuleId;
        std::optional<QStringList> excluded;
    };

    QList<StyleRule> listedRules() const;
    bool canWrite() const;
    bool tooLong(const Draft &draft) const;
    bool canSave(const Draft &draft) const;
    bool isAdded(const QString &suggestionId) const;
    void setLine(const QString &message, bool editorOpen);
    bool send(Pending pending, qint64 baseRevision);
    void applyRules(const std::optional<QList<StyleRule>> &rules, qint64 revision);
    void finishPending(bool saved);
    QString failureLine(int status, const QByteArray &body, bool offline);

    const QString m_scope;
    const QString m_target;
    const QString m_group;
    const int m_suggestionLimit;

    std::optional<QList<StyleRule>> m_rules;
    qint64 m_revision = 0;
    bool m_hasRuleRecords = false;
    bool m_fresh = false;
    QStringList m_excluded;
    QList<StyleRule> m_voiceRules;
    QList<StyleRule> m_globalRules;

    std::optional<Draft> m_draft;
    std::optional<Pending> m_pending;
    QString m_editorMessage;
    QString m_listMessage;
    QString m_addingSuggestion;
    QHash<QString, QString> m_toggleErrors;
};

} // namespace Kivi
