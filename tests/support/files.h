#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

namespace support {

inline bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

inline bool writeExecutable(const QString &path, const QByteArray &contents) {
    return write(path, contents)
           && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

inline int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

class ScopedEnv {
public:
    explicit ScopedEnv(const char *name, const QByteArray &value) : m_name(name) {
        m_had = qEnvironmentVariableIsSet(name);
        m_old = qgetenv(name);
        qputenv(name, value);
    }
    ~ScopedEnv() {
        if (m_had)
            qputenv(m_name.constData(), m_old);
        else
            qunsetenv(m_name.constData());
    }

private:
    QByteArray m_name;
    QByteArray m_old;
    bool m_had = false;
};

// A private, signed-out profile for a window and the service it starts.
struct ServiceProfile {
    QTemporaryDir dir;
    ScopedEnv config{"KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8()};
    ScopedEnv data{"KIVI_DATA_DIR", (dir.path() + "/data").toUtf8()};
    ScopedEnv runtime{"KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8()};
    ScopedEnv socket{"KIVI_SOCKET_PATH", (dir.path() + "/run/control.sock").toUtf8()};
    ScopedEnv secrets{"KIVI_DISABLE_SECRET_SERVICE", "1"};
};

} // namespace support
