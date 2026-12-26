#include "desktop/input/hyprland.h"

#include "core/timings.h"

#include <QProcess>
#include <QStringList>

namespace kivi::desktop {

using namespace Qt::StringLiterals;

namespace {

enum class Answer { Sent, Refused, Unknown };

Answer hyprctl(const QStringList &arguments) {
    QProcess process;
    process.start(u"hyprctl"_s, arguments);
    if (!process.waitForStarted(Kivi::kTimings.desktop.shortCommand))
        return Answer::Refused;
    // One that took too long may still have typed, so nothing is tried after it.
    if (!process.waitForFinished(Kivi::kTimings.desktop.listCommand)) {
        process.kill();
        process.waitForFinished(Kivi::kTimings.desktop.commandKill);
        return Answer::Unknown;
    }
    return process.readAllStandardOutput().trimmed() == "ok" ? Answer::Sent : Answer::Refused;
}

class HyprlandKeys : public KeySender {
public:
    explicit HyprlandKeys(std::unique_ptr<KeySender> fallback) : m_fallback(std::move(fallback)) {}

    bool ready(Message *why) override { return m_fallback->ready(why); }
    bool replacesHeldModifiers() const override { return true; }
    bool available(Message *why) override { return m_fallback->available(why); }

    bool paste(const std::optional<FocusedWindow> &window, bool terminal) override {
        const Answer answer = dispatch(modifiers(terminal), u"V"_s);
        return answer == Answer::Refused ? m_fallback->paste(window, terminal) : answer == Answer::Sent;
    }
    bool copy(const FocusedWindow &window, bool terminal) override {
        const Answer answer = dispatch(modifiers(terminal), u"C"_s);
        return answer == Answer::Refused ? m_fallback->copy(window, terminal) : answer == Answer::Sent;
    }
    bool pressReturn(const FocusedWindow &window) override {
        const Answer answer = dispatch({}, u"Return"_s);
        return answer == Answer::Refused ? m_fallback->pressReturn(window) : answer == Answer::Sent;
    }

private:
    static QString modifiers(bool terminal) { return terminal ? u"CTRL SHIFT"_s : u"CTRL"_s; }

    // Hyprland 0.57 takes Lua; an older one with a hyprlang config, the dispatcher.
    static Answer dispatch(const QString &mods, const QString &key) {
        const QString lua =
            u"hl.dispatch(hl.dsp.send_shortcut({ mods = \"%1\", key = \"%2\", window = \"activewindow\" }))"_s;
        const Answer evaluated = hyprctl({u"eval"_s, lua.arg(mods, key)});
        if (evaluated != Answer::Refused)
            return evaluated;
        return hyprctl({u"dispatch"_s, u"sendshortcut"_s, u"%1,%2,activewindow"_s.arg(mods, key)});
    }

    const std::unique_ptr<KeySender> m_fallback;
};

} // namespace

std::unique_ptr<KeySender> makeHyprlandKeys(std::unique_ptr<KeySender> fallback) {
    return std::make_unique<HyprlandKeys>(std::move(fallback));
}

} // namespace kivi::desktop
