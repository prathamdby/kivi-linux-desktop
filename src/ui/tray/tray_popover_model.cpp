#include "ui/tray/tray_popover_model.h"

#include "ui/tray/tray_menu.h"
#include "ui/tray/tray_rows.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>

using namespace Qt::StringLiterals;

namespace kivi::ui {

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

TrayPopoverModel::TrayPopoverModel(Copy copy, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_copy(copy ? std::move(copy) : Copy(copyToDesktop)), m_timings(timings), m_acks(timings),
      m_failedShown(FailedInitial) {
    m_acks.setRetried([this](const QString &key) { return isRetried(key); });
    connect(&m_acks, &CopyAcks::changed, this, &TrayPopoverModel::copyAcksChanged);
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(m_timings.tray.searchDebounce);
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

    const QList<Row> recentList =
        m_signedIn ? kivi::ui::recentRows({m_takes, m_clipboardOn ? m_clipboard : QList<Clip>(), m_recovered, m_failed},
                                          m_activeQuery)
                   : QList<Row>();
    const QList<Row> failedRowList =
        failedVisible() ? kivi::ui::failedRows(m_failed, m_failedShown, m_progress) : QList<Row>();
    const QVariantList recent = rowsToMaps(recentList);
    const QVariantList failed = rowsToMaps(failedRowList);

    const bool recentDiffers = recent != m_recentRows;
    const bool failedDiffers = failed != m_failedRows;
    m_recentRows = recent;
    m_failedRows = failed;
    const QStringList keys = focusKeys(recentList, failedRowList, retryBusy(), showMoreVisible());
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
    return QCoreApplication::translate("Kivi", "capture and show copied text on this device");
}

QString TrayPopoverModel::emptyText() const {
    if (!m_signedIn)
        return {};
    if (m_loadError)
        return QCoreApplication::translate("Kivi", "couldn’t refresh takes");
    if (m_loading || !m_recentRows.isEmpty())
        return {};
    if (!m_activeQuery.isEmpty())
        return QCoreApplication::translate("Kivi", "no matches");
    if (!m_failed.isEmpty())
        return {};
    return QCoreApplication::translate("Kivi", "nothing dictated yet — press %1 anywhere").arg(m_talkKey);
}

bool TrayPopoverModel::failedVisible() const {
    return m_signedIn && m_activeQuery.isEmpty() && !m_failed.isEmpty();
}

QString TrayPopoverModel::failedTitle() const {
    if (m_failed.size() > FailedInitial)
        return QCoreApplication::translate("Kivi", "failed takes · %1").arg(m_failed.size());
    return QCoreApplication::translate("Kivi", "failed takes");
}

bool TrayPopoverModel::retryBusy() const {
    return m_progress.busy;
}

bool TrayPopoverModel::retryAllVisible() const {
    return failedVisible() && !retryBusy() && retryableCount(m_failed) > 0;
}

QString TrayPopoverModel::retryAllTooltip() const {
    const int count = retryableCount(m_failed);
    return QCoreApplication::translate("Kivi", "retry %1 failed %2, one at a time")
        .arg(count)
        .arg(count == 1 ? QCoreApplication::translate("Kivi", "take") : QCoreApplication::translate("Kivi", "takes"));
}

QString TrayPopoverModel::retryAllName() const {
    return QCoreApplication::translate("Kivi", "retry all %1 available failed takes").arg(retryableCount(m_failed));
}

QString TrayPopoverModel::recoveryStatus() const {
    return kivi::ui::recoveryStatus(m_progress, retryableCount(m_failed));
}

bool TrayPopoverModel::recoveryDone() const {
    return !retryBusy() && m_progress.total > 0 && m_progress.failed == 0;
}

bool TrayPopoverModel::showMoreVisible() const {
    return failedVisible() && m_failed.size() > m_failedShown;
}

QVariantMap TrayPopoverModel::copyAcks() const {
    return m_acks.maps();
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
    m_acks.show(key, m_copy(text));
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
    m_acks.clear();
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

} // namespace kivi::ui
