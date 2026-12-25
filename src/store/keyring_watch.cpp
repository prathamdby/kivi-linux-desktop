#include "store/keyring_watch.h"

#include "store/securestore.h"

namespace kivi::store {

KeyringWatch::KeyringWatch(QString key, const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_key(std::move(key)) {
    m_timer.setInterval(timings.store.keyringRecheck);
    connect(&m_timer, &QTimer::timeout, this, &KeyringWatch::ask);
}

void KeyringWatch::start() {
    if (!m_timer.isActive())
        m_timer.start();
}

void KeyringWatch::stop() {
    m_timer.stop();
}

void KeyringWatch::checkNow() {
    if (waiting())
        ask();
}

void KeyringWatch::ask() {
    Kivi::SecureStore::keyringIsOpen(this, m_key, [this](bool open) {
        // Stopped, or already heard, while the question was on its way.
        if (!open || !m_timer.isActive())
            return;
        m_timer.stop();
        emit opened();
    });
}

} // namespace kivi::store
