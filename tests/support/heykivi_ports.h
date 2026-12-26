#pragma once

// A desktop with one text field and an account that answers as the service does.

#include "core/ports.h"
#include "heykivi.h"

#include <QList>
#include <QPointer>
#include <QTimer>

namespace support {

struct FakeField {
    bool answered = true, secure = false, editable = true, terminal = false, readable = true;
    QString id = "field-1";
    QJsonObject wire;
    QString value;
    int caret = 0, selectionStart = 0, selectionLength = 0;

    QString selection() const { return value.mid(selectionStart, selectionLength); }
    void set(const QString &text) {
        value = text;
        caret = int(text.size());
        selectionStart = selectionLength = 0;
    }
    void select(const QString &text) {
        selectionStart = int(value.indexOf(text));
        selectionLength = int(text.size());
    }
};

class FakePort : public QObject, public DesktopPort {
public:
    void selection(const std::optional<FocusedWindow> &, QObject *, std::function<void(Selection)>) override {}
    void screenContext(const std::optional<FocusedWindow> &, int, QObject *context,
                       std::function<void(Kivi::ScreenContext)> done) override {
        QTimer::singleShot(0, context, [this, done] { done(screen); });
    }
    void sensitivity(const std::optional<FocusedWindow> &, int, QObject *,
                     std::function<void(Kivi::SensitiveFocus)>) override {}
    bool wroteToClipboard(const QString &) const override { return false; }
    void watchClipboard(bool, QObject *, std::function<void(QString, Message)>) override {}
    bool isSensitive(const FocusedWindow &shown) const override { return shown.appId == "org.keepassxc.KeePassXC"; }
    bool isKivi(const FocusedWindow &shown) const override { return shown.appId == "kivi"; }
    void focusedWindow(QObject *context, std::function<void(std::optional<FocusedWindow>)> done) override {
        QTimer::singleShot(0, context, [this, done] { done(window); });
    }
    void focusedField(const std::optional<FocusedWindow> &, QObject *context,
                      std::function<void(FieldState)> done) override {
        const int after = slowReads > 0 ? 200 : 0;
        slowReads = qMax(0, slowReads - 1);
        QTimer::singleShot(after, context, [this, done] {
            FieldState state;
            if (silentReads > 0) {
                --silentReads;
                done(state);
                return;
            }
            state.answered = field.answered;
            state.secure = field.secure;
            state.editable = field.editable;
            state.terminal = field.terminal;
            state.id = field.id;
            if (field.readable && !field.secure)
                state.value = field.value;
            state.caret = field.caret;
            state.selection = field.readable ? field.selection() : QString();
            state.selectionStart = state.selection.isEmpty() ? -1 : field.selectionStart;
            state.wire = field.wire;
            done(state);
        });
    }
    void selectText(const std::optional<FocusedWindow> &, const QString &fieldId, int start, int length,
                    QObject *context, std::function<void(bool)> done) override {
        QTimer::singleShot(0, context, [this, fieldId, start, length, context, done] {
            const bool ok = fieldId == field.id;
            if (ok) {
                field.selectionStart = start;
                field.selectionLength = length;
                if (length == 0)
                    field.caret = start;
            }
            if (slowSelectReply)
                QTimer::singleShot(200, context, [done, ok] { done(ok); });
            else
                done(ok);
        });
    }
    void copyProbe(const FocusedWindow &, QObject *context, std::function<void(CopyProbe)> done) override {
        ++probes;
        QTimer::singleShot(0, context, [this, done] {
            if (unknownCopies > 0) {
                --unknownCopies;
                done({});
                return;
            }
            const QString selected = copyable.isNull() ? field.selection() : copyable;
            done({selected.isEmpty() ? CopyProbe::Nothing : CopyProbe::Text, selected});
        });
    }
    void deliver(const Delivery &delivery, std::function<void(DeliveryResult)> done) override {
        QTimer::singleShot(0, this, [this, delivery, done] {
            if (beforePaste)
                beforePaste();
            DeliveryResult result;
            result.ok = window && delivery.target && window->id == delivery.target->id
                        && (!delivery.replaces
                            || (delivery.replaces->fieldId == field.id
                                && delivery.replaces->selection == field.selection()));
            if (result.ok) {
                delivered << delivery.text;
                if (field.selectionLength > 0) {
                    field.value.replace(field.selectionStart, field.selectionLength, delivery.text);
                    field.caret = field.selectionStart + int(delivery.text.size());
                } else {
                    field.value.insert(field.caret, delivery.text);
                    field.caret += int(delivery.text.size());
                }
                field.selectionLength = 0;
                if (!pastedInto.isEmpty())
                    field.id = pastedInto;
                if (swallowPaste)
                    field.value = delivery.text.isEmpty() ? field.value : QString();
            }
            done(result);
        });
    }
    void copy(const QString &text, std::function<void(bool)> done) override {
        copied << text;
        QTimer::singleShot(0, this, [done] { done(true); });
    }
    bool isTerminal(const FocusedWindow &shown) const override { return shown.appId == "kitty"; }

    void focus(const QString &appId, const QString &id = "window-1") {
        window = FocusedWindow{appId, "Notes", id, 42};
    }

    std::optional<FocusedWindow> window;
    FakeField field;
    Kivi::ScreenContext screen;
    QStringList delivered, copied;
    int probes = 0;
    int silentReads = 0, slowReads = 0, unknownCopies = 0;
    bool swallowPaste = false, slowSelectReply = false;
    QString pastedInto;
    QString copyable;
    std::function<void()> beforePaste;
};

class FakeAccountPort : public QObject, public AccountPort {
public:
    std::optional<AccountScope> scope() const override { return current; }
    void bearer(QObject *context, BearerCallback done) override {
        if (silentBearer)
            return;
        QTimer::singleShot(0, context, [this, done] { done(bearerError.isEmpty(), "org-jwt", bearerError); });
    }
    void refreshBearer(QObject *, BearerCallback) override {}
    void usageChanged() override { ++usage; }
    void get(const QString &path, QObject *context, ApiCallback done) override {
        paths << path;
        if (silentReady)
            return;
        const QPointer<QObject> watch(context);
        QTimer::singleShot(0, context, [this, done, watch] {
            done(readyStatus == 200, readyStatus,
                 QJsonObject{{"contracts", QJsonObject{{"hey_kivi_edit", 1}, {"hey_kivi_edit_enabled", true}}}}, {});
            readyContextOutlivedReply = !watch.isNull();
        });
    }
    void post(const QString &path, const QJsonObject &body, QObject *context, ApiCallback done) override {
        paths << path;
        bodies << body;
        if (silent)
            return;
        QTimer::singleShot(0, context, [this, body, done] {
            if (status != 200)
                done(false, status, {}, {});
            else if (body.contains("hey_kivi_envelope"))
                done(true, 200, replyJson(body.value("request_id").toString(), envelope), {});
            else
                done(true, 200, {{"text", edited}}, {});
        });
    }

    int readyStatus = 200, status = 200;
    bool silent = false, silentReady = false, silentBearer = false, readyContextOutlivedReply = false;
    std::optional<AccountScope> current = AccountScope{"user-1", "org-1", "workspace-1"};
    QString bearerError;
    int usage = 0;
    QJsonObject envelope;
    QString edited;
    QStringList paths;
    QList<QJsonObject> bodies;
};

} // namespace support
