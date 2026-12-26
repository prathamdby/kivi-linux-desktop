#include "desktop/wayland/wl_clipboard.h"

#include "core/timings.h"
#include "desktop/loop.h"
#include "desktop/snapshot.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QStringList>

namespace kivi::desktop {

namespace {

bool isPlainText(const QString &mime) {
    return mime.startsWith(QLatin1String("text/plain")) || mime == QLatin1String("UTF8_STRING")
           || mime == QLatin1String("STRING") || mime == QLatin1String("TEXT");
}

// wl-copy offers one type, so the richest one stands for the content.
const Format &preferred(const Formats &formats) {
    for (const char *mime : {"image/png", "image/jpeg", "image/webp", "text/html", "text/plain;charset=utf-8",
                             "UTF8_STRING", "text/plain"}) {
        for (const Format &format : formats) {
            if (format.mime.compare(QLatin1String(mime), Qt::CaseInsensitive) == 0)
                return format;
        }
    }
    return formats.constFirst();
}

std::optional<QByteArray> paste(const QStringList &more, int timeoutMs) {
    return run(QStringLiteral("wl-paste"), QStringList{QStringLiteral("--no-newline")} + more, timeoutMs);
}

class WlClipboard : public Clipboard {
public:
    ~WlClipboard() override { stopWatching(); }

    ClipboardContent save() override {
        ClipboardContent content;
        const std::optional<QByteArray> listed =
            run(QStringLiteral("wl-paste"), {QStringLiteral("--list-types")}, Kivi::kTimings.desktop.wlList);
        // A clipboard that could not be listed is unknown, not empty: nothing
        // may be put back over it.
        if (!listed)
            return content;
        QStringList types;
        for (const QByteArray &line : listed->split('\n')) {
            const QString mime = QString::fromUtf8(line).trimmed();
            if (!mime.isEmpty() && !types.contains(mime))
                types.append(mime);
        }
        if (types.isEmpty()) {
            if (const auto text = paste({}, Kivi::kTimings.desktop.wlRead); text && !text->isEmpty())
                content.formats.append({QStringLiteral("text/plain;charset=utf-8"), *text});
            content.complete = true;
            return content;
        }
        return readFormats(types, [this](const QString &mime) {
            return paste({QStringLiteral("--type"), mime}, Kivi::kTimings.desktop.wlRead);
        });
    }

    bool own(const Formats &formats) override {
        if (formats.isEmpty())
            return clear();
        const Format &format = preferred(formats);
        QStringList arguments;
        // Left to itself wl-copy offers every name plain text goes by.
        if (!isPlainText(format.mime))
            arguments = {QStringLiteral("--type"), format.mime};
        m_owned = format;
        return run(QStringLiteral("wl-copy"), arguments, Kivi::kTimings.desktop.wlWrite, format.data).has_value();
    }

    bool clear() override {
        m_owned.reset();
        return run(QStringLiteral("wl-copy"), {QStringLiteral("--clear")}, Kivi::kTimings.desktop.wlWrite).has_value();
    }

    // No word comes when someone else copies, so the content is compared.
    bool owns() override {
        if (!m_owned)
            return false;
        QStringList type;
        if (!isPlainText(m_owned->mime))
            type = {QStringLiteral("--type"), m_owned->mime};
        const auto current = paste(type, Kivi::kTimings.desktop.wlRead);
        return current && *current == m_owned->data;
    }

    bool markedSecret() override {
        const std::optional<QByteArray> listed =
            run(QStringLiteral("wl-paste"), {QStringLiteral("--list-types")}, Kivi::kTimings.desktop.wlList);
        return listed && listed->split('\n').contains("x-kde-passwordManagerHint");
    }

    bool reportsRequests() const override { return false; }
    quint64 requests() const override { return 0; }

    std::optional<QString> text() override {
        const auto data = paste({}, Kivi::kTimings.desktop.wlRead);
        if (!data)
            return std::nullopt;
        return QString::fromUtf8(*data);
    }

    std::function<bool(int)> nextCopy() override {
        const QString before = text().value_or(QString());
        return [this, before](int timeoutMs) {
            QElapsedTimer clock;
            clock.start();
            while (clock.elapsed() < timeoutMs) {
                serveFor(Kivi::kTimings.desktop.wlPoll);
                const QString now = text().value_or(QString());
                if (!now.isEmpty() && now != before)
                    return true;
            }
            return false;
        };
    }

    void setWatched(bool on) override {
        if (!on) {
            stopWatching();
            return;
        }
        if (m_watcher)
            return;
        m_watcher = std::make_unique<QProcess>();
        connect(m_watcher.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                watchEnded(QT_TRANSLATE_NOOP(
                    "Desktop", "Clipboard capture could not start. Install wl-clipboard to capture copies."));
        });
        connect(m_watcher.get(), &QProcess::finished, this, [this] {
            watchEnded(QT_TRANSLATE_NOOP("Desktop", "Clipboard capture stopped. Turn it off and on to retry."));
        });
        // A capture that hangs must not hold back the next copy.
        const QString captureLimit =
            QStringLiteral("%1s").arg(Kivi::kTimings.desktop.clipboardCapture / 1000.0);
        m_watcher->start(QStringLiteral("wl-paste"),
                         {QStringLiteral("--type"), QStringLiteral("text"), QStringLiteral("--watch"),
                          QStringLiteral("timeout"), captureLimit, QCoreApplication::applicationFilePath(),
                          QStringLiteral("--clipboard-capture")});
    }

private:
    void watchEnded(const char *why) {
        if (!m_watcher)
            return;
        m_watcher.release()->deleteLater();
        Message message;
        message.source = why;
        emit watchFailed(message);
    }

    void stopWatching() {
        if (!m_watcher)
            return;
        m_watcher->disconnect(this);
        m_watcher->terminate();
        if (!m_watcher->waitForFinished(Kivi::kTimings.desktop.wlStop)) {
            m_watcher->kill();
            m_watcher->waitForFinished(Kivi::kTimings.desktop.wlStop);
        }
        m_watcher.reset();
    }

    std::optional<Format> m_owned;
    std::unique_ptr<QProcess> m_watcher;
};

} // namespace

std::unique_ptr<Clipboard> makeWlClipboard() {
    return std::make_unique<WlClipboard>();
}

} // namespace kivi::desktop
