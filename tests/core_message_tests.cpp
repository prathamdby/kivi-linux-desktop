// Filling a message's arguments, and the text a person sees.

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QTranslator>
#include <QtTest>

#include "core/message.h"
#include "ipc/protocol.h"
#include "ui/models/model.h"

using namespace Qt::StringLiterals;

namespace {

class KiviCatalog : public QTranslator {
public:
    QString translate(const char *context, const char *sourceText, const char *, int) const override {
        if (qstrcmp(context, "Kivi") != 0 || qstrcmp(sourceText, "Saved %1 and %2.") != 0)
            return {};
        return u"Gemte %2 og %1."_s;
    }
};

struct Installed {
    QTranslator *translator;
    explicit Installed(QTranslator *translator) : translator(translator) {
        QCoreApplication::installTranslator(translator);
    }
    ~Installed() { QCoreApplication::removeTranslator(translator); }
};

Message saved(const QStringList &args) {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Saved %1 and %2."), args, {}};
}

} // namespace

class CoreMessageTests : public QObject {
    Q_OBJECT

private slots:
    void argumentPercentIsLeftAlone() {
        const Message message = saved({u"100%1"_s, u"rest"_s});
        QCOMPARE(message.english(), u"Saved 100%1 and rest."_s);
        QCOMPARE(kivi::core::shown(message), u"Saved 100%1 and rest."_s);

        const QJsonObject payload{{u"error"_s, u"ENGLISH"_s},
                                  {u"errorSource"_s, u"Saved %1 and %2."_s},
                                  {u"errorArgs"_s, QJsonArray{u"100%1"_s, u"rest"_s}}};
        QCOMPARE(kivi::ipc::shownError(payload), u"Saved 100%1 and rest."_s);
        QCOMPARE(kivi::ui::errorText(payload), u"Saved 100%1 and rest."_s);
    }

    void laterArgumentPercentIsLeftAlone() {
        QCOMPARE(saved({u"first"_s, u"100%1"_s}).english(), u"Saved first and 100%1."_s);
    }

    void fillMatchesOnePassArg() {
        const QString pattern = u"%2 before %1, again %1."_s;
        const QStringList args{u"100%1"_s, u"rest"_s};
        QCOMPARE(kivi::core::fill(pattern, args), pattern.arg(args.at(0), args.at(1)));
        QCOMPARE(kivi::core::fill(u"%1%"_s, {u"50"_s}), QString(u"%1%"_s).arg(u"50"_s));
        QCOMPARE(kivi::core::fill(u"%L1 left"_s, {u"100%1"_s}), QString(u"%L1 left"_s).arg(u"100%1"_s));
        QCOMPARE(kivi::core::fill(u"Saved %1 and %2."_s, {u"only"_s}),
                 QString(u"Saved %1 and %2."_s).arg(u"only"_s));
        QCOMPARE(kivi::core::fill(u"%%1 %1"_s, {u"100%1"_s}), QString(u"%%1 %1"_s).arg(u"100%1"_s));
        QCOMPARE(kivi::core::fill(u"%10 and %1"_s, {u"a"_s, u"b"_s}),
                 QString(u"%10 and %1"_s).arg(u"a"_s, u"b"_s));
    }

    void shownTranslatesThenFills() {
        KiviCatalog catalog;
        const Installed installed(&catalog);
        const Message message = saved({u"100%1"_s, u"rest"_s});
        QCOMPARE(kivi::core::shown(message), u"Gemte rest og 100%1."_s);
        QCOMPARE(message.english(), u"Saved 100%1 and rest."_s);
    }

    void rawTextIsShownAsIs() {
        const Message message = Message::text(u"100%1"_s);
        QCOMPARE(message.english(), u"100%1"_s);
        QCOMPARE(kivi::core::shown(message), u"100%1"_s);
        QCOMPARE(kivi::core::shown(Message{}), QString());
        QVERIFY(Message{}.isEmpty());
    }

    void wireErrorBecomesOneMessage() {
        const QJsonObject plain{{u"error"_s, u"100%1"_s}};
        QCOMPARE(kivi::ipc::errorMessage(plain).english(), u"100%1"_s);
        QCOMPARE(kivi::ui::errorText(QJsonObject{{u"detail"_s, u"plain"_s}}, u"detail"_s), u"plain"_s);

        const QJsonObject numbered{{u"errorSource"_s, u"HTTP %1."_s}, {u"errorArgs"_s, QJsonArray{404}}};
        QCOMPARE(kivi::ipc::shownError(numbered), u"HTTP 404."_s);
        QCOMPARE(kivi::ui::errorText(numbered), u"HTTP 404."_s);

        Message message;
        message.source = "Saved %1 and %2.";
        message.args = {u"100%1"_s, u"rest"_s};
        QJsonObject object;
        kivi::ipc::insertError(object, message, true);
        QCOMPARE(kivi::core::shown(kivi::ipc::errorMessage(object)), u"Saved 100%1 and rest."_s);
    }
};

QTEST_GUILESS_MAIN(CoreMessageTests)
#include "core_message_tests.moc"
