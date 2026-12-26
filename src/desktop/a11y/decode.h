#pragma once

#include "desktop/a11y/bus.h"

#include "core/screen.h"

#include <QList>
#include <QString>
#include <QVariant>

#include <optional>

namespace kivi::desktop {

inline constexpr int kMaxNodes = 1500;
inline constexpr int kMaxDepth = 50;
inline constexpr int kMaxVisited = 4000;
inline constexpr int kMaxProbeVisited = 600;
inline constexpr int kMaxNodeValueChars = 10000;
inline constexpr int kMaxFocusedValueChars = 2000;
inline constexpr int kMaxCursorChars = 1500;
inline constexpr int kMaxSelectedChars = 40000;
inline constexpr int kMaxFieldChars = 40000;
inline constexpr int kMaxFieldSelectionChars = 20001;
inline constexpr int kStateFocused = 12;
inline constexpr int kStateEditable = 7;
inline constexpr int kStateActive = 1;
inline constexpr int kStateMultiLine = 17;
inline constexpr int kStateSelectable = 22;
inline constexpr int kStateSelected = 23;
inline constexpr int kStateShowing = 25;
inline constexpr int kStateVisible = 30;
inline constexpr uint kRolePasswordText = 40;

inline const QString kAccessible = QStringLiteral("org.a11y.atspi.Accessible");
inline const QString kText = QStringLiteral("org.a11y.atspi.Text");
inline const QString kValue = QStringLiteral("org.a11y.atspi.Value");
inline const QString kComponent = QStringLiteral("org.a11y.atspi.Component");
inline const QString kProperties = QStringLiteral("org.freedesktop.DBus.Properties");
inline const QString kRegistry = QStringLiteral("org.a11y.atspi.Registry");
inline const QString kDesktop = QStringLiteral("/org/a11y/atspi/accessible/root");
inline const QString kNullPath = QStringLiteral("/org/a11y/atspi/null");

struct Ref {
    QString service;
    QString path;
    bool valid() const { return !path.isEmpty() && path != kNullPath; }
};

QString normalized(const QString &value);
QString trimmed(const QString &value);
QString cap(const QString &value, int maxChars);
bool secureRole(const QString &role);
bool skipRole(const QString &role);
bool textRole(const QString &role);
bool selectableRole(const QString &role);
bool terminalRole(const QString &role);
bool stateBit(const QList<uint> &states, int bit);
QString axRole(const QString &role, const QList<uint> &states);
bool namesMatch(const QString &wanted, const QString &have);
bool titleMatches(const QString &wanted, const QString &have);
int utf16At(const QString &text, int codePoint);
int codePointAt(const QString &text, int utf16);

QVariant first(const CallReply &reply);
std::optional<int> integer(const CallReply &reply);
QList<Ref> childrenOf(const QVariant &value, const QString &fallback);
QList<uint> statesOf(const QVariant &value);
bool extentsOf(const QVariant &value, Kivi::ScreenFrame *frame);
bool extentsOf(const CallReply &reply, Kivi::ScreenFrame *frame);
bool selectionOf(const CallReply &reply, int *start, int *end);

} // namespace kivi::desktop
