#pragma once

#include "core/timings.h"
#include "store/keyring_watch.h"

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>

namespace kivi::store {

// One encrypted file and this installation's key for it, which lives in the
// keyring or in a 0600 file under the app data directory. A file that cannot be
// read for now is never replaced. A keyring that has failed to answer is not
// asked again until it says, without prompting, that it is open.
class SealedFile : public QObject {
    Q_OBJECT

public:
    enum class State {
        // What the file holds has been handed out, or there is no file.
        Read,
        // Its content or its key cannot be had now, and it is left as it is.
        Unreadable,
        // No key will ever open it; writing replaces it.
        Lost
    };

    struct Content {
        QByteArray bytes;
        // False for a file found in the clear.
        bool sealed = true;
    };

    SealedFile(QString path, QString keyName, const Kivi::Timings &timings = Kivi::kTimings,
               QObject *parent = nullptr);

    // Of the last read, write or removal. Unreadable before the first one.
    State state() const { return m_state; }
    // Waits for the keyring when it has to ask. Empty unless state() is then Read.
    Content read();
    // Refused while the file is unreadable or no key can be had.
    bool write(const QByteArray &plain);
    bool remove();

signals:
    // The keyring had failed and is open again: worth another try.
    void keyringOpened();

private:
    struct Keys {
        // The one to write with first.
        QList<QByteArray> found;
        bool keyringAnswered = false;
        bool fileReadable = false;
    };

    Keys keys();
    QByteArray writingKey();

    QString m_path;
    QString m_keyName;
    // The key that opened the file or that it was written with.
    QByteArray m_key;
    State m_state = State::Unreadable;
    // Waiting once the keyring has failed, and until then it is not asked again.
    KeyringWatch m_watch;
};

} // namespace kivi::store
