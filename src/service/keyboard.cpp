#include "service/keyboard.h"

#include "take/heykivi/assistant.h"

#include <QJsonArray>

using namespace Qt::StringLiterals;

namespace kivi::service {

namespace {

using kivi::core::HotkeyChord;

QString actionName(HotkeyEvent::Action action) {
    switch (action) {
    case HotkeyEvent::Dictate: return u"dictate"_s;
    case HotkeyEvent::Edit: return u"edit"_s;
    case HotkeyEvent::PasteLast: return u"pasteLast"_s;
    case HotkeyEvent::Cancel: return u"cancel"_s;
    }
    Q_UNREACHABLE_RETURN(QString());
}

QString changeName(BoundShortcut::Change change) {
    switch (change) {
    case BoundShortcut::Here: return u"here"_s;
    case BoundShortcut::Dialog: return u"dialog"_s;
    case BoundShortcut::Config: return u"config"_s;
    }
    Q_UNREACHABLE_RETURN(QString());
}

QString storageOf(const std::optional<HotkeyChord> &chord) { return chord ? chord->storage() : QString(); }

// The chord to bind: the one in the settings, else this desktop's. An empty one is off.
std::optional<HotkeyChord> chosen(const std::optional<QString> &stored, const std::optional<HotkeyChord> &fallback) {
    return stored ? kivi::core::parseHotkeyChord(*stored) : fallback;
}

QJsonObject line(const BoundShortcut &shortcut) {
    QJsonObject object{{u"action"_s, actionName(shortcut.action)},
                       {u"bound"_s, shortcut.bound},
                       {u"keys"_s, shortcut.keys},
                       {u"hold"_s, shortcut.hold},
                       {u"change"_s, changeName(shortcut.change)},
                       {u"lines"_s, QJsonArray::fromStringList(shortcut.lines)}};
    ipc::insertError(object, shortcut.problem, true); // why it is not bound
    return object;
}

} // namespace

Keyboard::Keyboard(DesktopPort &desktop, TakePort &take, take::heykivi::Assistant &heyKivi,
                   const SettingsStore &settings, ipc::Server &server, QObject *parent)
    : QObject(parent), m_desktop(desktop), m_take(take), m_heyKivi(heyKivi), m_settings(settings), m_server(server) {
    m_server.topic(u"hotkeys"_s, [this] { return topic(); });
    connect(&m_settings, &SettingsStore::changed, this, [this](const Settings &before) {
        const Settings &now = m_settings.current();
        if (before.hotkeyChord != now.hotkeyChord || before.heyKiviChord != now.heyKiviChord
            || before.pasteLastChord != now.pasteLastChord) {
            bind();
            m_server.publish(u"hotkeys"_s);
        }
    });
}

void Keyboard::start() {
    bind();
    m_desktop.watchHotkeys(this, [this](const HotkeyEvent &event) { press(event); });
    m_desktop.shortcuts(this, [this](const QList<BoundShortcut> &bound) {
        m_bound = bound;
        m_server.publish(u"hotkeys"_s);
    });
}

void Keyboard::bind() {
    const Settings &settings = m_settings.current();
    const Shortcuts defaults = m_desktop.defaultShortcuts();
    Shortcuts wanted;
    wanted.dictate = chosen(settings.hotkeyChord, defaults.dictate);
    wanted.edit = chosen(settings.heyKiviChord, defaults.edit);
    wanted.pasteLast = chosen(settings.pasteLastChord, std::nullopt);
    m_desktop.bindShortcuts(wanted);
}

// A refusal reaches the person through the notice the take raises.
void Keyboard::press(const HotkeyEvent &event) {
    if (event.action == HotkeyEvent::PasteLast && event.pressed)
        emit pasteLastPressed();
    if (event.action == HotkeyEvent::Edit) {
        // A backend that does not stamp its edges yet leaves the time at zero.
        m_heyKivi.press(event.pressed, event.at > 0 ? event.at : monotonicMs());
        return;
    }
    if (event.action != HotkeyEvent::Dictate)
        return;
    const TakeCommand command = event.pressed ? TakeCommand::Start : TakeCommand::Stop;
    if (!m_heyKivi.takesOver(command))
        m_take.command(command, {}, [](bool, const QJsonObject &, const Message &) {});
}

QJsonObject Keyboard::topic() const {
    QJsonArray bound;
    for (const BoundShortcut &shortcut : m_bound)
        bound.append(line(shortcut));
    const Shortcuts defaults = m_desktop.defaultShortcuts();
    return QJsonObject{{u"bound"_s, bound},
                       {u"canGrabEscape"_s, m_desktop.canGrabEscape()},
                       {u"defaults"_s, QJsonObject{{u"dictate"_s, storageOf(defaults.dictate)},
                                                   {u"edit"_s, storageOf(defaults.edit)},
                                                   {u"pasteLast"_s, storageOf(defaults.pasteLast)}}}};
}

} // namespace kivi::service
