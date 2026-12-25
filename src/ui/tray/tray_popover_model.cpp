#include "ui/tray/tray_popover_model.h"

#include "ui/tray/tray_menu.h"
#include "ui/tray/tray_rows.h"

#include <QClipboard>
#include <QGuiApplication>

using namespace Qt::StringLiterals;

namespace Kivi::Tray {

namespace {

constexpr int FailedInitial = 5;
constexpr int FailedStep = 20;

bool copyToDesktop(const QString &text) {
    QClipboard *clipboard = QGuiApplication::clipboard();
    if (!clipboard)
        return false;
    clipboard->setText(text);
    return true;
}

QString keyOf(const QVariant &row) {
    return row.toMap().value(u"key"_s).toString();
}

template <typename T, typename Parse>
QList<T> parseList(const QVariantList &values, Parse parse) {
    QList<T> parsed;
    for (const QVariant &value : values)
        parsed.append(parse(value.toMap()));
    return parsed;
}

TrayPopoverModel::NarrationTone toneFrom(const QString &tone) {
    if (tone == u"warn"_s)
        return TrayPopoverModel::NarrationTone::Warn;
    if (tone == u"listen"_s)
        return TrayPopoverModel::NarrationTone::Listen;
    if (tone == u"dim"_s)
        return TrayPopoverModel::NarrationTone::Dim;
    return TrayPopoverModel::NarrationTone::Plain;
}

} // namespace

TrayPopoverModel::TrayPopoverModel(Copy copy, PopoverTimings timings, QObject *parent)
    : QObject(parent), m_copy(copy ? std::move(copy) : Copy(copyToDesktop)), m_timings(timings),
      m_failedShown(FailedInitial), m_ackTimers(new QObject(this)) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(m_timings.searchDebounceMs);
    connect(&m_debounce, &QTimer::timeout, this, &TrayPopoverModel::applySearch);
}

void TrayPopoverModel::setSignedIn(bool signedIn) {
    if (m_signedIn == signedIn)
        return;
    m_signedIn = signedIn;
    // Another account starts with nothing typed and nothing acknowledged.
    m_debounce.stop();
    m_activeQuery.clear();
    if (!m_searchQuery.isEmpty()) {
        m_searchQuery.clear();
        emit searchQueryChanged();
    }
    reset();
}

QString TrayPopoverModel::narrationTone() const {
    switch (m_narrationTone) {
    case NarrationTone::Warn:
        return u"warn"_s;
    case NarrationTone::Listen:
        return u"listen"_s;
    case NarrationTone::Dim:
        return u"dim"_s;
    case NarrationTone::Plain:
        return {};
    }
    return {};
}

void TrayPopoverModel::setNarrationTone(const QString &tone) {
    set(m_narrationTone, toneFrom(tone));
}

QVariantList TrayPopoverModel::takes() const {
    QVariantList values;
    for (const Take &take : m_takes) {
        values.append(QVariantMap{{u"id"_s, take.id},
                                  {u"created_at"_s, take.createdAt},
                                  {u"mode"_s, take.mode},
                                  {u"status"_s, take.status},
                                  {u"raw_text"_s, take.rawText},
                                  {u"formatted_text"_s, take.formattedText},
                                  {u"app_name"_s, take.appName},
                                  {u"iconSource"_s, take.iconSource}});
    }
    return values;
}

QVariantList TrayPopoverModel::clipboardEntries() const {
    QVariantList values;
    for (const Clip &clip : m_clipboard) {
        values.append(QVariantMap{{u"id"_s, clip.id},
                                  {u"createdAt"_s, clip.createdAt},
                                  {u"text"_s, clip.text},
                                  {u"source"_s, clip.source}});
    }
    return values;
}

QVariantList TrayPopoverModel::recoveredTakes() const {
    QVariantList values;
    for (const Recovered &recovered : m_recovered) {
        values.append(QVariantMap{{u"takeId"_s, recovered.takeId},
                                  {u"retriedAt"_s, recovered.retriedAt},
                                  {u"text"_s, recovered.text},
                                  {u"app_name"_s, recovered.appName},
                                  {u"iconSource"_s, recovered.iconSource}});
    }
    return values;
}

QVariantList TrayPopoverModel::failedTakes() const {
    QVariantList values;
    for (const FailedTake &failed : m_failed) {
        QVariantMap map{{u"id"_s, failed.id},
                        {u"raw_text"_s, failed.rawText},
                        {u"formatted_text"_s, failed.formattedText},
                        {u"app_name"_s, failed.appName},
                        {u"iconSource"_s, failed.iconSource},
                        {u"canRetry"_s, failed.canRetry}};
        if (failed.sourceKnown)
            map.insert(u"hasSource"_s, failed.hasSource);
        values.append(map);
    }
    return values;
}

QVariantMap TrayPopoverModel::recoveryProgress() const {
    return {{u"busy"_s, m_progress.busy},
            {u"completed"_s, m_progress.completed},
            {u"total"_s, m_progress.total},
            {u"recovered"_s, m_progress.recovered},
            {u"failed"_s, m_progress.failed},
            {u"activeKey"_s, m_progress.activeKey},
            {u"message"_s, m_progress.message}};
}

void TrayPopoverModel::setTakes(const QVariantList &takes) {
    set(m_takes, parseList<Take>(takes, takeFromMap));
}

void TrayPopoverModel::setClipboardEntries(const QVariantList &entries) {
    set(m_clipboard, parseList<Clip>(entries, clipFromMap));
}

void TrayPopoverModel::setRecoveredTakes(const QVariantList &recovered) {
    set(m_recovered, parseList<Recovered>(recovered, recoveredFromMap));
}

void TrayPopoverModel::setFailedTakes(const QVariantList &failed) {
    set(m_failed, parseList<FailedTake>(failed, failedFromMap));
}

void TrayPopoverModel::setRecoveryProgress(const QVariantMap &progress) {
    set(m_progress, recoveryFromMap(progress));
}

void TrayPopoverModel::setSearchQuery(const QString &query) {
    const QString clamped = query.left(SearchMaxLength);
    if (clamped == m_searchQuery)
        return;
    m_searchQuery = clamped;
    emit searchQueryChanged();
    m_debounce.start();
}

void TrayPopoverModel::applySearch() {
    const QString query = m_searchQuery.trimmed();
    if (query == m_activeQuery)
        return;
    m_activeQuery = query;
    if (!query.isEmpty())
        m_failedShown = FailedInitial;
    rebuild();
}

void TrayPopoverModel::rebuild(const QString &reveal) {
    const QString focused = m_focusedKey;
    const bool focusWasInRows = m_focusKeys.contains(focused);

    const QList<Row> recentRows =
        m_signedIn ? Kivi::Tray::recentRows({m_takes, m_clipboardOn ? m_clipboard : QList<Clip>(), m_recovered, m_failed},
                                            m_activeQuery)
                   : QList<Row>();
    const QList<Row> failedRowList =
        failedVisible() ? Kivi::Tray::failedRows(m_failed, m_failedShown, m_progress) : QList<Row>();
    const QVariantList recent = rowsToMaps(recentRows);
    const QVariantList failed = rowsToMaps(failedRowList);

    const bool recentDiffers = recent != m_recentRows;
    const bool failedDiffers = failed != m_failedRows;
    m_recentRows = recent;
    m_failedRows = failed;
    const QStringList keys = focusKeys(recentRows, failedRowList, retryBusy(), showMoreVisible());
    const bool keysDiffer = keys != m_focusKeys;
    m_focusKeys = keys;

    emit changed();
    if (recentDiffers)
        emit recentRowsChanged();
    if (failedDiffers)
        emit failedRowsChanged();

    if (!reveal.isEmpty()) {
        for (const QString &key : keys) {
            if (key == reveal || key.startsWith(reveal + QLatin1Char(':'))) {
                emit focusRequested(key);
                return;
            }
        }
        emit focusRequested(QStringLiteral("search"));
    } else if (focusWasInRows && (recentDiffers || failedDiffers || keysDiffer)) {
        emit focusRequested(keys.contains(focused) ? focused : QStringLiteral("search"));
    }
}

QString TrayPopoverModel::clipboardLabel() const {
    return clipboardToggleLabel(m_clipboardOn);
}

QString TrayPopoverModel::clipboardTooltip() const {
    if (!m_captureError.isEmpty())
        return m_captureError;
    if (!m_persistenceError.isEmpty())
        return m_persistenceError;
    return QStringLiteral("capture and show copied text on this device");
}

QString TrayPopoverModel::emptyText() const {
    if (!m_signedIn)
        return {};
    if (m_loadError)
        return QStringLiteral("couldn’t refresh takes");
    if (m_loading || !m_recentRows.isEmpty())
        return {};
    if (!m_activeQuery.isEmpty())
        return QStringLiteral("no matches");
    if (!m_failed.isEmpty())
        return {};
    return QStringLiteral("nothing dictated yet — press %1 anywhere").arg(m_talkKey);
}

bool TrayPopoverModel::failedVisible() const {
    return m_signedIn && m_activeQuery.isEmpty() && !m_failed.isEmpty();
}

QString TrayPopoverModel::failedTitle() const {
    if (m_failed.size() > FailedInitial)
        return QStringLiteral("failed takes · %1").arg(m_failed.size());
    return QStringLiteral("failed takes");
}

bool TrayPopoverModel::retryBusy() const {
    return m_progress.busy;
}

bool TrayPopoverModel::retryAllVisible() const {
    return failedVisible() && !retryBusy() && retryableCount(m_failed) > 0;
}

QString TrayPopoverModel::retryAllTooltip() const {
    const int count = retryableCount(m_failed);
    return QStringLiteral("retry %1 failed %2, one at a time")
        .arg(count)
        .arg(count == 1 ? QStringLiteral("take") : QStringLiteral("takes"));
}

QString TrayPopoverModel::retryAllName() const {
    return QStringLiteral("retry all %1 available failed takes").arg(retryableCount(m_failed));
}

QString TrayPopoverModel::recoveryStatus() const {
    return Kivi::Tray::recoveryStatus(m_progress, retryableCount(m_failed));
}

bool TrayPopoverModel::recoveryDone() const {
    return !retryBusy() && m_progress.total > 0 && m_progress.failed == 0;
}

bool TrayPopoverModel::showMoreVisible() const {
    return failedVisible() && m_failed.size() > m_failedShown;
}

QVariantMap TrayPopoverModel::copyAcks() const {
    QVariantMap acks;
    for (auto it = m_acks.begin(); it != m_acks.end(); ++it) {
        acks.insert(it.key(), QVariantMap{{QStringLiteral("text"), it->text},
                                          {QStringLiteral("error"), it->error},
                                          {QStringLiteral("fading"), it->fading}});
    }
    return acks;
}

QString TrayPopoverModel::rowText(const QString &key) const {
    for (const QVariantList *rows : {&m_recentRows, &m_failedRows}) {
        for (const QVariant &row : *rows) {
            if (keyOf(row) == key)
                return row.toMap().value(QStringLiteral("text")).toString();
        }
    }
    return {};
}

bool TrayPopoverModel::isRetried(const QString &key) const {
    for (const QVariant &row : m_recentRows) {
        if (keyOf(row) == key)
            return row.toMap().value(QStringLiteral("retried")).toBool();
    }
    return false;
}

void TrayPopoverModel::copyRow(const QString &key) {
    const QString text = rowText(key);
    if (text.trimmed().isEmpty())
        return;
    const bool copied = m_copy(text);
    const auto existing = m_acks.find(key);
    if (existing != m_acks.end() && existing->timer)
        existing->timer->deleteLater();
    auto *timer = new QObject(m_ackTimers);
    m_acks.insert(key, {copied ? u"copied — go paste it"_s : u"couldn’t copy — try again"_s, !copied, false, timer});
    emit copyAcksChanged();
    // A failure stays up until the popover closes.
    if (copied)
        QTimer::singleShot(m_timings.copyAckMs, timer, [this, key, timer] { expireAck(key, timer); });
}

void TrayPopoverModel::expireAck(const QString &key, QObject *timer) {
    const auto ack = m_acks.find(key);
    if (ack == m_acks.end() || ack->timer != timer)
        return;
    if (isRetried(key)) {
        removeAck(key, timer);
        return;
    }
    ack->fading = true;
    emit copyAcksChanged();
    QTimer::singleShot(m_timings.copyFadeMs, timer, [this, key, timer] { removeAck(key, timer); });
}

void TrayPopoverModel::removeAck(const QString &key, QObject *timer) {
    const auto ack = m_acks.find(key);
    if (ack == m_acks.end() || ack->timer != timer)
        return;
    timer->deleteLater();
    m_acks.remove(key);
    emit copyAcksChanged();
}

void TrayPopoverModel::showMoreFailed() {
    if (!showMoreVisible())
        return;
    const QString reveal = m_failed.at(m_failedShown).id;
    m_failedShown += FailedStep;
    rebuild(reveal);
}

void TrayPopoverModel::reset() {
    m_failedShown = FailedInitial;
    m_focusedKey.clear();
    if (!m_acks.isEmpty()) {
        for (const Ack &ack : m_acks) {
            if (ack.timer)
                delete ack.timer;
        }
        m_acks.clear();
        emit copyAcksChanged();
    }
    rebuild();
}

void TrayPopoverModel::toggleClipboard() {
    if (m_signedIn)
        emit clipboardToggleRequested(!m_clipboardOn);
}

void TrayPopoverModel::retry(const QString &key) {
    if (!retryBusy())
        emit retryRequested(key);
}

void TrayPopoverModel::retryAll() {
    if (retryAllVisible())
        emit retryAllRequested();
}

void TrayPopoverModel::dismissFailed(const QString &key) {
    if (!retryBusy())
        emit dismissFailedRequested(key);
}

void TrayPopoverModel::open() {
    emit dismissRequested();
    emit openRequested();
}

void TrayPopoverModel::openHistory() {
    emit dismissRequested();
    emit historyRequested(m_searchQuery.trimmed());
}

void TrayPopoverModel::openSettings() {
    emit dismissRequested();
    emit settingsRequested();
}

void TrayPopoverModel::quit() {
    emit dismissRequested();
    emit quitRequested();
}

} // namespace Kivi::Tray
