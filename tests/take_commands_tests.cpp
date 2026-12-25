// The answer to every command in every stage of a take (architecture 4.2).

#include "take/commands.h"

#include <QtTest>

using namespace kivi::take;

Q_DECLARE_METATYPE(kivi::take::Answer)

class TakeCommandsTests : public QObject {
    Q_OBJECT

private slots:
    void everyCommandInEveryStage_data() {
        QTest::addColumn<TakeCommand>("command");
        QTest::addColumn<std::optional<Slot>>("slot");
        QTest::addColumn<Answer>("answer");

        struct Column {
            const char *name;
            std::optional<Slot> slot;
        };
        const QList<Column> columns{
            {"idle", {}},
            {"dictation authorizing", Slot{Kind::Dictation, Stage::Authorizing}},
            {"dictation connecting", Slot{Kind::Dictation, Stage::Connecting}},
            {"dictation listening", Slot{Kind::Dictation, Stage::Listening}},
            {"dictation finishing", Slot{Kind::Dictation, Stage::Finishing}},
            {"edit authorizing", Slot{Kind::Edit, Stage::Authorizing}},
            {"edit connecting", Slot{Kind::Edit, Stage::Connecting}},
            {"edit listening", Slot{Kind::Edit, Stage::Listening}},
            {"edit finishing", Slot{Kind::Edit, Stage::Finishing}},
            {"edit requesting", Slot{Kind::Edit, Stage::Requesting}},
            {"recording retry authorizing", Slot{Kind::RecordingRetry, Stage::Authorizing}},
            {"recording retry connecting", Slot{Kind::RecordingRetry, Stage::Connecting}},
            {"recording retry listening", Slot{Kind::RecordingRetry, Stage::Listening}},
            {"recording retry finishing", Slot{Kind::RecordingRetry, Stage::Finishing}},
            {"text retry requesting", Slot{Kind::TextRetry, Stage::Requesting}},
        };

        const Answer none = Answer::Ignore, clear = Answer::ClearError, cue = Answer::PlayStartCue;
        const Answer start = Answer::StartDictation, read = Answer::ReadSelection, end = Answer::EndSpeech;
        const Answer drop = Answer::Discard, busy = Answer::RefuseBusy;
        const Answer queue = Answer::QueueRetry, queueAll = Answer::QueueAllRetries;
        struct Row {
            const char *name;
            TakeCommand command;
            QList<Answer> answers;
        };
        // clang-format off
        const QList<Row> rows{
            //                                        idle   dictation: A  C     L     F     edit: A  C     L     F     R     retry: A   C      L      F      text retry
            {"start",       TakeCommand::Start,      {start, cue,  none, none, none, drop, end,  end,  none, none, start, start, start, start, start}},
            {"toggle",      TakeCommand::Toggle,     {start, drop, end,  end,  none, drop, end,  end,  none, none, start, start, start, start, start}},
            {"stop",        TakeCommand::Stop,       {none,  drop, end,  end,  none, drop, end,  end,  none, none, none,  none,  none,  none,  none}},
            {"cancel",      TakeCommand::Cancel,     {clear, drop, drop, drop, drop, drop, drop, drop, drop, drop, none,  none,  none,  none,  none}},
            {"edit_cancel", TakeCommand::EditCancel, {clear, drop, drop, drop, drop, drop, drop, drop, drop, drop, none,  none,  none,  none,  none}},
            {"edit_start",  TakeCommand::EditStart,  {read,  busy, busy, busy, busy, none, none, none, none, none, read,  read,  read,  read,  read}},
            {"edit_toggle", TakeCommand::EditToggle, {read,  busy, busy, busy, busy, drop, end,  end,  none, none, read,  read,  read,  read,  read}},
            {"edit_stop",   TakeCommand::EditStop,   {none,  none, none, none, none, drop, end,  end,  none, none, none,  none,  none,  none,  none}},
            {"take_retry",  TakeCommand::Retry,      QList<Answer>(columns.size(), queue)},
            {"take_retry_all", TakeCommand::RetryAll, QList<Answer>(columns.size(), queueAll)},
        };
        // clang-format on
        for (const Row &row : rows) {
            QCOMPARE(row.answers.size(), columns.size());
            for (qsizetype i = 0; i < columns.size(); ++i)
                QTest::addRow("%s, %s", row.name, columns[i].name)
                    << row.command << columns[i].slot << row.answers[i];
        }
    }

    void everyCommandInEveryStage() {
        QFETCH(TakeCommand, command);
        QFETCH(std::optional<Slot>, slot);
        QFETCH(Answer, answer);
        QCOMPARE(answerTo(command, slot), answer);
    }
};

QTEST_GUILESS_MAIN(TakeCommandsTests)
#include "take_commands_tests.moc"
