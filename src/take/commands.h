#pragma once

#include "core/ports.h"

#include <optional>

// The answer to every command in every stage of a take (architecture 4.2).
namespace kivi::take {

enum class Kind {
    Dictation,
    Edit,           // Hey Kivi: a spoken instruction for the selected text
    RecordingRetry, // a saved recording sent again
    TextRetry,      // saved raw text formatted again
};

enum class Stage {
    Authorizing, // waiting for a token and the focused window
    Connecting,  // the socket is opening; the microphone is already buffered
    Listening,
    Finishing,  // the speech has ended, waiting for the final text
    Requesting, // waiting for the edited or formatted text
};

struct Slot {
    Kind kind;
    Stage stage;
};

enum class Answer {
    Ignore,
    ClearError,
    PlayStartCue,
    StartDictation, // replaces a retry
    ReadSelection,  // the first step of an edit; replaces a retry once there is text
    EndSpeech,
    Discard,
    RefuseBusy,
    QueueRetry,
    QueueAllRetries,
};

constexpr bool isRetry(Kind kind) {
    return kind == Kind::RecordingRetry || kind == Kind::TextRetry;
}

// `slot` is empty when no take is running.
Answer answerTo(TakeCommand command, std::optional<Slot> slot);

} // namespace kivi::take
