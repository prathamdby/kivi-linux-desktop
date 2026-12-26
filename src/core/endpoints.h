#pragma once

#include <QString>

namespace Kivi {

// Every server Kivi talks to, and where the browser comes back after sign-in.
struct Endpoints {
    QString kratos = QStringLiteral("https://login.sarvam.ai/identity/");
    QString auth = QStringLiteral("https://auth.sarvam.ai/");
    QString rest = QStringLiteral("https://kivi.sarvam.ai/");
    QString dictation = QStringLiteral("wss://kivi.sarvam.ai/v1/dictate/stream");
    QString signInLanding = QStringLiteral("https://kivi.sarvam.ai/auth/done/windows");
    QString googleStart = QStringLiteral("https://kivi.sarvam.ai/auth/google/start");
    quint16 loopbackPort = 51234;

    QString loopback() const { return QStringLiteral("http://127.0.0.1:%1").arg(loopbackPort); }
    QString loopbackCallback() const { return loopback() + QStringLiteral("/callback"); }
};

inline const Endpoints kEndpoints;

} // namespace Kivi
