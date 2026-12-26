#pragma once

// What a replaced service hands to the one that takes its place.

// "1" in the new service's environment when the old one was incognito, so that
// it already is before its watchers and hotkeys arm.
inline constexpr char kIncognitoVariable[] = "KIVI_INCOGNITO";
