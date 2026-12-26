#pragma once

// A desktop that answers when the test says so.

#include "core/ports.h"

#include <QPointer>

#include <utility>

namespace support {

// Answers that wait for release(), or go out on the next turn of the event loop.
// As the ports promise, an answer whose context is gone is dropped.
class Answers {
public:
    void post(QObject *context, std::function<void()> answer) {
        if (hold)
            m_held.append({context, std::move(answer)});
        else
            QMetaObject::invokeMethod(context, std::move(answer), Qt::QueuedConnection);
    }
    int waiting() const {
        int count = 0;
        for (const auto &held : m_held)
            count += held.first ? 1 : 0;
        return count;
    }
    void release() {
        hold = false;
        for (const auto &[context, answer] : std::exchange(m_held, {}))
            if (context)
                answer();
    }

    bool hold = false;

private:
    QList<std::pair<QPointer<QObject>, std::function<void()>>> m_held;
};

class FakeDesktopPort : public DesktopPort {
public:
    void focusedWindow(QObject *context, std::function<void(std::optional<FocusedWindow>)> done) override {
        windows.post(context, [this, done] { done(window); });
    }
    void selection(const std::optional<FocusedWindow> &, QObject *context,
                   std::function<void(Selection)> done) override {
        ++selectionReads;
        selections.post(context, [this, done] { done(selected); });
    }
    void screenContext(const std::optional<FocusedWindow> &, int budgetMs, QObject *context,
                       std::function<void(Kivi::ScreenContext)> done) override {
        screenBudgetMs = budgetMs;
        screens.post(context, [this, done] { done(screen); });
    }
    void sensitivity(const std::optional<FocusedWindow> &, int, QObject *context,
                     std::function<void(Kivi::SensitiveFocus)> done) override {
        focuses.post(context, [this, done] { done(focus); });
    }
    void deliver(const Delivery &delivery, std::function<void(DeliveryResult)> done) override {
        deliveries.append(delivery);
        pastes.post(&m_always, [this, delivery, done] {
            DeliveryResult result = pasteResult;
            result.submitted = result.submitted && delivery.pressReturn;
            done(result);
        });
    }
    void copy(const QString &, std::function<void(bool)> done) override { done(true); }
    bool wroteToClipboard(const QString &) const override { return false; }
    void watchClipboard(bool, QObject *, std::function<void(QString, Message)>) override {}
    bool isTerminal(const FocusedWindow &window) const override { return window.appId == QLatin1String("kitty"); }
    bool isSensitive(const FocusedWindow &window) const override { return window.appId == QLatin1String("keepassxc"); }
    bool isKivi(const FocusedWindow &window) const override {
        return window.appId == QLatin1String("kivi") || window.appId == QLatin1String("io.github.prathamdby.kivi");
    }

    std::optional<FocusedWindow> window = FocusedWindow{"firefox", "Chat", "0xabc", 4242};
    Selection selected{false, "selected words"};
    Kivi::ScreenContext screen;
    Kivi::SensitiveFocus focus = Kivi::SensitiveFocus::Clear;
    DeliveryResult pasteResult{true, true, {}};
    QList<Delivery> deliveries;
    int selectionReads = 0;
    int screenBudgetMs = 0;
    Answers windows, selections, screens, focuses, pastes;

private:
    QObject m_always;
};

} // namespace support
