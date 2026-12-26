#include "desktop/a11y/reader.h"

#include "core/timings.h"
#include "desktop/a11y/budget.h"
#include "desktop/a11y/field.h"
#include "desktop/a11y/walk.h"

#include <memory>

namespace kivi::desktop {
namespace {

class Reader : public AccessibilityReader {
public:
    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &window, int budgetMs) override {
        Budget budget(m_bus, budgetMs);
        if (!budget)
            return Kivi::SensitiveFocus::Unknown;
        const Target target = resolve(budget, window);
        if (!target.found && !target.titleMissed)
            return Kivi::SensitiveFocus::Unknown;
        return probe(budget, target);
    }

    Selection selection(const std::optional<FocusedWindow> &window, int budgetMs) override {
        const Kivi::ScreenContext context = read(window, budgetMs);
        Selection result;
        result.sensitive = context.sensitiveFocus;
        result.text = context.selectedText;
        return result;
    }

    // Without a window nothing says the active app is the one asked about, and
    // its text must not be sent.
    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &window, int budgetMs) override {
        return window ? read(window, budgetMs) : Kivi::ScreenContext{};
    }

    FieldState focusedField(const std::optional<FocusedWindow> &window, int budgetMs) override {
        budgetMs = qMin(budgetMs, Kivi::kTimings.desktop.screenContext);
        Budget budget(m_bus, budgetMs);
        if (!budget)
            return {};
        const Target target = resolve(budget, window);
        if (!target.found)
            return {};
        const std::optional<Node> node = focusedNode(budget, target);
        if (!node || budget.timedOut())
            return {};
        return readField(budget, target, *node);
    }

    bool selectText(const std::optional<FocusedWindow> &window, const QString &fieldId, int start, int length,
                    int budgetMs) override {
        if (start < 0 || length < 0 || fieldId.isEmpty())
            return false;
        Budget budget(m_bus, budgetMs);
        if (!budget)
            return false;
        return selectInField(budget, window, fieldId, start, length);
    }

    std::optional<FocusedWindow> activeWindow(int budgetMs) override {
        Budget budget(m_bus, budgetMs);
        if (!budget)
            return std::nullopt;
        const Target target = activeTarget(budget);
        if (!target.found)
            return std::nullopt;
        FocusedWindow window;
        window.appId = target.appName;
        window.title = target.title;
        window.pid = target.pid;
        return window;
    }

private:
    Kivi::ScreenContext read(const std::optional<FocusedWindow> &window, int budgetMs) {
        Budget budget(m_bus, budgetMs);
        if (!budget)
            return {};
        const Target target = resolve(budget, window);
        if (target.found)
            return readScreen(budget, target);
        Kivi::ScreenContext context;
        context.sensitiveFocus =
            target.titleMissed && probe(budget, target) == Kivi::SensitiveFocus::Sensitive;
        return context;
    }

    AtspiBus m_bus;
};

} // namespace

std::unique_ptr<AccessibilityReader> makeAtspiReader() { return std::make_unique<Reader>(); }

} // namespace kivi::desktop
