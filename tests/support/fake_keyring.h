#pragma once

// A secret-tool on PATH that keeps its items as files and can be told to
// misbehave, with the answers the real one gives. See fixtures/secret-tool.

#include "files.h"

#include <QDir>
#include <QFile>

namespace support {

inline QByteArray readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Modes: "" works, "slow" never answers a lookup in time, "slowstore" takes a
// while to store, "nostore" reads but takes nothing new, "fail" cannot be
// reached, "locked" holds its items but will not give them up, "hidden" holds
// them without even admitting it, "none" is a desktop without a secret service.
class FakeKeyring {
public:
    explicit FakeKeyring(const QString &root) : m_root(root) {}

    bool install() {
        const QString tool = m_root + "/bin/secret-tool";
        return QDir().mkpath(m_root + "/bin") && QDir().mkpath(m_root + "/keyring")
               && QFile::copy(QStringLiteral(KIVI_TEST_DATA_DIR "/fixtures/secret-tool"), tool)
               && QFile::setPermissions(tool, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }

    QByteArray path() const { return (m_root + "/bin:" + qEnvironmentVariable("PATH")).toUtf8(); }
    bool become(const QByteArray &mode) { return write(m_root + "/mode", mode); }
    QString item(const QString &key) const { return m_root + "/keyring/" + key; }
    QByteArray value(const QString &key) const { return readAll(item(key)); }
    int calls(const QString &verb) const {
        int count = 0;
        for (const QByteArray &line : readAll(m_root + "/secret.log").split('\n'))
            count += line.startsWith(verb.toUtf8() + ' ');
        return count;
    }

private:
    QString m_root;
};

} // namespace support
