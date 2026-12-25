#include "ui/models/clipboardmodel.h"

#include <QGuiApplication>
#include <QClipboard>
#include <QJsonArray>
#include <QJsonObject>

namespace kivi::ui {

ClipboardModel::ClipboardModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("clipboard")) {
            applyPayload(unwrapEvent(payload));
            emit changed();
        }
    });
}

void ClipboardModel::signedOut() {
    Model::signedOut();
    m_rows.clear();
    m_count = 0;
    m_enabled = false;
    m_owner.clear();
    m_error.clear();
    m_loading = false;
    emit changed();
}

void ClipboardModel::refresh() {
    m_error.clear();
    if (!signedIn()) {
        m_rows.clear();
        m_count = 0;
        m_enabled = false;
        m_owner.clear();
        m_loading = false;
        emit changed();
        return;
    }
    if (unavailable(m_error)) {
        m_loading = false;
        emit changed();
        return;
    }
    m_loading = true;
    emit changed();
    request(QStringLiteral("clipboard_get"), {}, [this](bool ok, const QJsonObject &result, const Message &error) {
        if (!ok) {
            m_loading = false;
            m_error = error.raw;
            emit changed();
            return;
        }
        if (result.contains(QStringLiteral("rows"))) {
            applyPayload(result);
            emit changed();
        }
    });
}

void ClipboardModel::copyText(const QString &text) {
    copy(text, true);
}

void ClipboardModel::copyClip(const QString &text) {
    copy(text, false);
}

void ClipboardModel::remove(const QString &text) {
    mutate(QStringLiteral("clipboard_remove"), {{QStringLiteral("text"), text}},
           tr("Sign in to manage clipboard history."));
}

void ClipboardModel::clear() {
    mutate(QStringLiteral("clipboard_clear"), {}, tr("Sign in to manage clipboard history."));
}

void ClipboardModel::copy(const QString &text, bool withSource) {
    if (text.isEmpty())
        return;
    if (client()->connected() && signedIn()) {
        QJsonObject params{{QStringLiteral("text"), text}};
        if (withSource)
            params.insert(QStringLiteral("source"), QStringLiteral("kivi"));
        request(QStringLiteral("clipboard_copy"), params,
                [this](bool ok, const QJsonObject &result, const Message &error) {
                    if (!ok) {
                        m_loading = false;
                        m_error = error.raw;
                        emit changed();
                        return;
                    }
                    if (result.contains(QStringLiteral("rows"))) {
                        applyPayload(result);
                        emit changed();
                    }
                });
        return;
    }
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}

void ClipboardModel::mutate(const QString &command, const QJsonObject &params,
                            const QString &signedOutError) {
    m_error.clear();
    if (!signedIn()) {
        m_error = signedOutError;
        emit changed();
        return;
    }
    if (unavailable(m_error)) {
        emit changed();
        return;
    }
    request(command, params, [this](bool ok, const QJsonObject &result, const Message &error) {
        if (!ok) {
            m_loading = false;
            m_error = error.raw;
            emit changed();
            return;
        }
        if (result.contains(QStringLiteral("rows"))) {
            applyPayload(result);
            emit changed();
        }
    });
}

void ClipboardModel::applyPayload(const QJsonObject &payload) {
    m_rows = payload.value(QStringLiteral("rows")).toArray().toVariantList();
    m_count = payload.value(QStringLiteral("count")).toInt();
    m_enabled = payload.value(QStringLiteral("enabled")).toBool(false);
    m_owner = payload.value(QStringLiteral("owner")).toString();
    m_error = errorText(payload);
    m_loading = payload.value(QStringLiteral("loading")).toBool(false);
}

} // namespace kivi::ui
