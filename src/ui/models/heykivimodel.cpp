#include "ui/models/heykivimodel.h"

using namespace Qt::StringLiterals;

namespace kivi::ui {

HeyKiviModel::HeyKiviModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == "hey_kivi"_L1)
            apply(unwrapEvent(payload));
    });
    connect(&client, &kivi::ipc::Client::connectedChanged, this, [this] {
        if (!this->client()->connected())
            apply({});
    });
}

// The box is redrawn only when it differs, so that a change of hint leaves a half-typed reply alone.
void HeyKiviModel::apply(QJsonObject published) {
    const QString hint = published.take("hint"_L1).toString();
    const bool listening = published.take("listening"_L1).toBool();
    if (hint != m_hint || listening != m_listening) {
        m_hint = hint;
        m_listening = listening;
        emit statusChanged();
    }
    const QVariantMap box = published.toVariantMap();
    if (box != m_box) {
        m_box = box;
        emit boxChanged();
    }
}

void HeyKiviModel::send(const QString &command, const QJsonObject &params) {
    request(command, params);
}

void HeyKiviModel::open() {
    send(u"hey_kivi_open"_s);
}

void HeyKiviModel::close() {
    send(u"hey_kivi_close"_s);
}

void HeyKiviModel::copy(const QString &text) {
    send(u"hey_kivi_copy"_s, {{u"text"_s, text}});
}

void HeyKiviModel::copyOriginal() {
    send(u"hey_kivi_copy_original"_s);
}

void HeyKiviModel::undo() {
    send(u"hey_kivi_undo"_s);
}

void HeyKiviModel::cancel() {
    send(u"hey_kivi_cancel"_s);
}

void HeyKiviModel::followUp() {
    send(u"hey_kivi_follow_up"_s);
}

void HeyKiviModel::answer(const QString &text) {
    send(u"hey_kivi_answer"_s, {{u"text"_s, text}});
}

void HeyKiviModel::commitText(const QString &text) {
    send(u"hey_kivi_commit"_s, {{u"text"_s, text}});
}

void HeyKiviModel::edit(const QString &instruction) {
    send(u"hey_kivi_edit"_s, {{u"instruction"_s, instruction}});
}

void HeyKiviModel::select(int event) {
    send(u"hey_kivi_select"_s, {{u"event"_s, event}});
}

void HeyKiviModel::toggleExpanded() {
    send(u"hey_kivi_expand"_s);
}

void HeyKiviModel::setHovered(bool hovered) {
    send(u"hey_kivi_hover"_s, {{u"hovered"_s, hovered}});
}

} // namespace kivi::ui
