#include "take/commands.h"

namespace kivi::take {

namespace {

// Ends the speech of a take that is recording, and drops one that has not got so far.
Answer endOrDiscard(Stage stage) {
    switch (stage) {
    case Stage::Authorizing:
        return Answer::Discard;
    case Stage::Connecting:
    case Stage::Listening:
        return Answer::EndSpeech;
    case Stage::Finishing:
    case Stage::Requesting:
        return Answer::Ignore;
    }
    Q_UNREACHABLE_RETURN(Answer::Ignore);
}

Answer whileIdle(TakeCommand command) {
    switch (command) {
    case TakeCommand::Start:
    case TakeCommand::Toggle:
        return Answer::StartDictation;
    case TakeCommand::EditStart:
    case TakeCommand::EditToggle:
        return Answer::ReadSelection;
    case TakeCommand::Cancel:
    case TakeCommand::EditCancel:
        return Answer::ClearError;
    default:
        return Answer::Ignore;
    }
}

// Stop and Cancel leave a retry running; only a new take replaces it.
Answer duringRetry(TakeCommand command) {
    const Answer answer = whileIdle(command);
    return answer == Answer::ClearError ? Answer::Ignore : answer;
}

Answer duringDictation(TakeCommand command, Stage stage) {
    switch (command) {
    case TakeCommand::Start:
        return stage == Stage::Authorizing ? Answer::PlayStartCue : Answer::Ignore;
    case TakeCommand::Toggle:
    case TakeCommand::Stop:
        return endOrDiscard(stage);
    case TakeCommand::Cancel:
    case TakeCommand::EditCancel:
        return Answer::Discard;
    case TakeCommand::EditStart:
    case TakeCommand::EditToggle:
        return Answer::RefuseBusy;
    default:
        return Answer::Ignore;
    }
}

// The dictation key submits an edit, as on Windows.
Answer duringEdit(TakeCommand command, Stage stage) {
    switch (command) {
    case TakeCommand::Start:
    case TakeCommand::Toggle:
    case TakeCommand::Stop:
    case TakeCommand::EditToggle:
    case TakeCommand::EditStop:
        return endOrDiscard(stage);
    case TakeCommand::Cancel:
    case TakeCommand::EditCancel:
        return Answer::Discard;
    default:
        return Answer::Ignore;
    }
}

} // namespace

Answer answerTo(TakeCommand command, std::optional<Slot> slot) {
    if (command == TakeCommand::Retry)
        return Answer::QueueRetry;
    if (command == TakeCommand::RetryAll)
        return Answer::QueueAllRetries;
    if (!slot)
        return whileIdle(command);
    switch (slot->kind) {
    case Kind::Dictation:
        return duringDictation(command, slot->stage);
    case Kind::Edit:
        return duringEdit(command, slot->stage);
    case Kind::RecordingRetry:
    case Kind::TextRetry:
        return duringRetry(command);
    }
    Q_UNREACHABLE_RETURN(Answer::Ignore);
}

} // namespace kivi::take
