#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

namespace kivi::audio {

// What `parec --verbose` says on stderr: how many channels it sends, and why it
// failed. It has to run with LC_ALL=C and no PULSE_LOG settings, because those
// change its messages.
class ParecLog {
public:
    void read(const QByteArray &bytes);

    std::optional<int> channels() const { return m_channels; }
    QString problem() const; // without the ordinary messages; empty if there were only those

private:
    void readLine(const QByteArray &line);

    QByteArray m_unfinished; // a line whose end has not come yet
    QByteArray m_problem;
    std::optional<int> m_channels;
};

} // namespace kivi::audio
