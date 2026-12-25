#pragma once

#include <QCoreApplication>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <optional>

namespace kivi::take::heykivi {

struct Words {
    Q_DECLARE_TR_FUNCTIONS(HeyKivi)
};

QString wireAppId(const QString &appId);
QString appName(const QString &appId); // empty when the app is not known

enum class Surface { Plain, CodeEditor, Canvas, Spreadsheet };
Surface surfaceOf(const QString &appId, const QString &title);
bool isMonacoEditor(const QString &appId, const QString &title);
bool isBrowser(const QString &appId);
bool isGoogleDocs(const QString &appId, const QString &title);
bool isPlainText(const QString &text);

QString keepEdgeSpaces(const QString &selected, const QString &replacement);

struct UndoPlan {
    int start = 0;
    int length = 0;
    QString original;
};
std::optional<UndoPlan> undoPlan(const QString &before, const QString &after, const QString &inserted);

struct ScreenProjection {
    QJsonObject screen;
    bool drifted = false;
};
// What goes with a request: the field as it was at the press, and the nodes read
// just before sending if the field has not changed in between.
ScreenProjection projectScreen(const QJsonObject &frozenField, const QJsonObject &read);

enum class Keep { Service, Selection, Nowhere, Password, SwitchedApp, TextChanged, CouldNotPut, Unconfirmed };
QString keptStatus(Keep keep);
QString keptReason(Keep keep);
QString notPastedLine(Keep keep, const QString &appName);
QString keptBanner(Keep keep);

struct Dictation {
    QString appId, fieldId, raw, pasted, valueAfter;
    qint64 at = 0;
};

class LastDictations {
public:
    static constexpr qint64 kMaxAgeMs = 15 * 60 * 1000;
    static constexpr int kApps = 16;

    void remember(const Dictation &dictation);
    std::optional<Dictation> find(const QString &appId, qint64 now) const;
    void forget(const QString &appId);
    void retireOpenings();
    void clear() { m_entries.clear(); }

private:
    QList<Dictation> m_entries;
};

} // namespace kivi::take::heykivi
