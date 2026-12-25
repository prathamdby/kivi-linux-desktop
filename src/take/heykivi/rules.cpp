#include "take/heykivi/rules.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QStringList>

namespace kivi::take::heykivi {

namespace {

QString siteTitle(const QString &appId, const QString &title) {
    if (!isBrowser(appId))
        return QString();
    static const QRegularExpression suffix(
        "\\s+[-—]\\s+(google chrome|chrome|chromium|brave|microsoft edge|mozilla firefox|opera|vivaldi|librewolf|"
        "zen browser|personal|work)$");
    QString page = title.toLower().trimmed().remove(QChar(0x200b));
    for (auto match = suffix.match(page); match.hasMatch(); match = suffix.match(page))
        page = page.left(match.capturedStart()).trimmed();
    return page;
}

bool isSite(const QString &page, const QString &site) {
    if (page == site)
        return true;
    for (const char *separator : {" - ", " – ", " — ", " | ", ") "}) {
        if (page.endsWith(QString::fromUtf8(separator) + site))
            return true;
    }
    return false;
}

bool isSpace(QChar c) {
    return c == QLatin1Char('\t') || c == QLatin1Char(' ') || c == QChar(0x00a0);
}

} // namespace

QString appName(const QString &appId) {
    if (appId == wireAppId(QString()))
        return QString();
    QStringList words = appId.section(u'.', -1).split(u'-', Qt::SkipEmptyParts);
    for (QString &word : words)
        word[0] = word.at(0).toUpper();
    return words.join(u' ');
}

QString wireAppId(const QString &appId) {
    const QString key = appId.trimmed();
    if (key.isEmpty())
        return QStringLiteral("unknown");
    static const QRegularExpression safe("^[A-Za-z0-9._+-]{1,160}$");
    if (safe.match(key).hasMatch())
        return key;
    QString wire = key;
    wire.replace(QRegularExpression("[^A-Za-z0-9._+-]+"), "_");
    while (wire.startsWith('_'))
        wire.remove(0, 1);
    while (wire.endsWith('_'))
        wire.chop(1);
    if (wire.isEmpty())
        wire = QStringLiteral("app");
    const QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex().left(8);
    return wire.left(151) + '+' + QString::fromLatin1(hash);
}

bool isBrowser(const QString &appId) {
    static const QRegularExpression browser("chrom|firefox|brave|edge|opera|vivaldi|librewolf|zen|epiphany|falkon");
    return browser.match(appId.toLower()).hasMatch();
}

bool isGoogleDocs(const QString &appId, const QString &title) {
    return isSite(siteTitle(appId, title), "google docs");
}

bool isMonacoEditor(const QString &appId, const QString &title) {
    static const QStringList editors{"code", "code-oss", "code-insiders", "code-url-handler", "codium", "vscodium",
                                     "cursor", "windsurf"};
    return editors.contains(appId.toLower()) || isSite(siteTitle(appId, title), "visual studio code");
}

Surface surfaceOf(const QString &appId, const QString &title) {
    const QString id = appId.toLower();
    const QString page = siteTitle(appId, title);
    static const QStringList editors{"antigravity", "sublime_text", "sublime-text", "dev.zed.zed", "zed"};
    if (isMonacoEditor(appId, title) || editors.contains(id) || id.startsWith("jetbrains-"))
        return Surface::CodeEditor;
    if (id.contains("figma") || id == "libreoffice-impress" || isSite(page, "figma") || isSite(page, "canva")
        || isSite(page, "google slides"))
        return Surface::Canvas;
    if (id == "libreoffice-calc" || id == "gnumeric" || isSite(page, "google sheets"))
        return Surface::Spreadsheet;
    return Surface::Plain;
}

bool isPlainText(const QString &text) {
    if (text.isEmpty() || text.size() > 40000 || text.contains('`') || text.contains("~~~"))
        return false;
    static const QRegularExpression markup(
        "^ *>"
        "|^ {0,3}#{1,6}[ \\t]+\\S"
        "|^ {0,3}[-*+][ \\t]+"
        "|^ *[0-9]+[.)] "
        "|^[ \\t]*\\|?[ \\t]*:?-{3,}:?[ \\t]*\\|"
        "|(?<![\\p{L}\\p{N}*\\\\])\\*{1,2}(?=[\\p{L}\\p{N}\"'(])[^*\\r\\n]*?[\\p{L}\\p{N}.!?:;,)\"']\\*{1,2}(?![\\p{L}\\p{N}*])"
        "|\\[[^\\[\\]\\r\\n]+\\]\\([^()\\s]+\\)"
        "|https?://\\S",
        QRegularExpression::MultilineOption);
    return !markup.match(text).hasMatch();
}

QString keepEdgeSpaces(const QString &selected, const QString &replacement) {
    if (selected.isEmpty() || replacement.isEmpty())
        return replacement;
    int leading = 0;
    while (leading < selected.size() && isSpace(selected.at(leading)))
        ++leading;
    if (leading == selected.size())
        return replacement;
    int trailing = 0;
    while (isSpace(selected.at(selected.size() - 1 - trailing)))
        ++trailing;
    QString result = replacement;
    if (leading > 0 && !replacement.front().isSpace())
        result.prepend(selected.left(leading));
    if (trailing > 0 && !replacement.back().isSpace())
        result.append(selected.right(trailing));
    return result;
}

std::optional<UndoPlan> undoPlan(const QString &before, const QString &after, const QString &inserted) {
    if (inserted.isEmpty())
        return std::nullopt;
    const qsizetype start = after.indexOf(inserted);
    if (start < 0 || after.indexOf(inserted, start + 1) >= 0)
        return std::nullopt;
    const qsizetype tail = after.size() - start - inserted.size();
    if (before.size() < start + tail || before.left(start) != after.left(start) || before.right(tail) != after.right(tail))
        return std::nullopt;
    const QString original = before.mid(start, before.size() - tail - start);
    if (original.isEmpty() || original == inserted)
        return std::nullopt;
    return UndoPlan{int(start), int(inserted.size()), original};
}

ScreenProjection projectScreen(const QJsonObject &frozenField, const QJsonObject &read) {
    const QString field = QStringLiteral("focused_field"), nodes = QStringLiteral("screen_nodes");
    QJsonObject now = read.value(field).toObject();
    const QString value = QStringLiteral("value");
    if (!now.isEmpty() && !now.contains(value) && frozenField.value(value) == QJsonValue(QString()))
        now.insert(value, QString());
    ScreenProjection projection;
    if (!frozenField.isEmpty())
        projection.screen.insert(field, frozenField);
    else if (!now.isEmpty())
        projection.screen.insert(field, now);

    if (frozenField.isEmpty() || now == frozenField) {
        if (!read.value(nodes).toArray().isEmpty())
            projection.screen.insert(nodes, read.value(nodes));
        return projection;
    }
    if (now.isEmpty())
        return projection;

    QJsonObject before = frozenField, after = now;
    const QJsonValue was = before.take(QStringLiteral("value"));
    const QJsonValue is = after.take(QStringLiteral("value"));
    const bool unavailable = was.isUndefined() || is.isUndefined()
                             || (was.toString().size() > 2000 && is.toString() == was.toString().left(2000));
    projection.drifted = before != after || !unavailable;
    return projection;
}

QString keptStatus(Keep keep) {
    switch (keep) {
    case Keep::Service:
    case Keep::Selection:
    case Keep::Nowhere:
    case Keep::Password:
        return QStringLiteral("kept_in_orb");
    case Keep::Unconfirmed:
        return QStringLiteral("posted_unverified");
    case Keep::SwitchedApp:
    case Keep::TextChanged:
    case Keep::CouldNotPut:
        break;
    }
    return QStringLiteral("not_applied");
}

QString keptReason(Keep keep) {
    switch (keep) {
    case Keep::Service:
        return QStringLiteral("service_requested_orb");
    case Keep::Selection:
        return QStringLiteral("selection_present");
    case Keep::Nowhere:
        return QStringLiteral("no_editable_target");
    case Keep::Password:
        return QStringLiteral("secure_input");
    case Keep::SwitchedApp:
        return QStringLiteral("app_changed");
    case Keep::TextChanged:
        return QStringLiteral("target_changed");
    case Keep::CouldNotPut:
        return QStringLiteral("paste_failed");
    case Keep::Unconfirmed:
        break;
    }
    return QString();
}

QString notPastedLine(Keep keep, const QString &appName) {
    const QString app = appName.trimmed().isEmpty() ? Words::tr("the app") : appName;
    switch (keep) {
    case Keep::Service:
    case Keep::Selection:
        return QString();
    case Keep::Nowhere:
        return Words::tr("Nowhere to type, so it’s here.");
    case Keep::Password:
        return Words::tr("Kivi doesn’t type into password fields, so it kept the result here.");
    case Keep::SwitchedApp:
        return Words::tr("You switched apps before Kivi finished, so it kept the result here.");
    case Keep::TextChanged:
        return Words::tr("The text in %1 changed, so Kivi kept the result here.").arg(app);
    case Keep::Unconfirmed:
        return Words::tr("Kivi couldn’t confirm it went into %1, so it’s here too.")
            .arg(app);
    case Keep::CouldNotPut:
        break;
    }
    return Words::tr("Kivi couldn’t put it in %1, so it kept it here.").arg(app);
}

QString keptBanner(Keep keep) {
    switch (keep) {
    case Keep::Service:
    case Keep::Unconfirmed:
        return QString();
    case Keep::Selection:
    case Keep::Nowhere:
        return Words::tr("no text box found, copy from here");
    case Keep::Password:
        return Words::tr("this field is protected — text is in the bar");
    case Keep::SwitchedApp:
    case Keep::TextChanged:
        return Words::tr("focus changed — text is here");
    case Keep::CouldNotPut:
        break;
    }
    return Words::tr("couldn't paste — copy from here");
}

void LastDictations::remember(const Dictation &dictation) {
    forget(dictation.appId);
    m_entries.append(dictation);
    while (m_entries.size() > kApps)
        m_entries.removeFirst();
}

std::optional<Dictation> LastDictations::find(const QString &appId, qint64 now) const {
    for (const Dictation &entry : m_entries) {
        if (entry.appId == appId && now - entry.at <= kMaxAgeMs)
            return entry;
    }
    return std::nullopt;
}

void LastDictations::forget(const QString &appId) {
    m_entries.removeIf([&appId](const Dictation &entry) { return entry.appId == appId; });
}

void LastDictations::retireOpenings() {
    for (Dictation &entry : m_entries)
        entry.raw.clear();
}

} // namespace kivi::take::heykivi
