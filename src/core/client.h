#pragma once

// The client identity Kivi's service expects: it accepts dictation only from its
// own desktop app, so requests name that app and the release this was built from.
namespace Kivi {

inline constexpr char kClientPlatform[] = "windows";
inline constexpr char kClientVersion[] = "1.9.9";
inline constexpr char kClientBuild[] = "f3b93a688b94";

} // namespace Kivi
