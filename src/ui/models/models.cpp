#include "ui/models/models.h"

#include "ui/answer_window.h"

#include <QQmlContext>

namespace kivi::ui {

Models::Models(kivi::ipc::Client &client, QObject *parent)
    : QObject(parent),
      m_serviceLink(client, this),
      m_accountModel(client, this),
      m_recordModel(client, this),
      m_settingsModel(client, this),
      m_historyModel(client, this),
      m_shortcutsModel(client, this),
      m_dictionaryModel(client, this),
      m_memoryModel(client, this),
      m_stylesModel(client, this),
      m_privacyModel(client, this),
      m_usageModel(client, this),
      m_clipboardModel(client, this),
      m_heyKiviModel(client, this) {
    for (Model *model : {static_cast<Model *>(&m_accountModel), static_cast<Model *>(&m_recordModel),
                         static_cast<Model *>(&m_settingsModel), static_cast<Model *>(&m_historyModel),
                         static_cast<Model *>(&m_shortcutsModel), static_cast<Model *>(&m_dictionaryModel),
                         static_cast<Model *>(&m_memoryModel), static_cast<Model *>(&m_stylesModel),
                         static_cast<Model *>(&m_privacyModel), static_cast<Model *>(&m_usageModel),
                         static_cast<Model *>(&m_clipboardModel), static_cast<Model *>(&m_heyKiviModel)}) {
        connect(model, &Model::notice, &m_serviceLink, &ServiceLink::showError);
    }
}

Models::~Models() = default;

void Models::openAnswerWindow(const QQmlContext &pill) {
    m_answerWindow = std::make_unique<AnswerWindow>(pill, m_heyKiviModel, m_settingsModel);
}

void Models::install(QQmlContext *context) {
    context->setContextProperty(QStringLiteral("serviceLink"), &m_serviceLink);
    context->setContextProperty(QStringLiteral("accountModel"), &m_accountModel);
    context->setContextProperty(QStringLiteral("recordModel"), &m_recordModel);
    context->setContextProperty(QStringLiteral("settingsModel"), &m_settingsModel);
    context->setContextProperty(QStringLiteral("historyModel"), &m_historyModel);
    context->setContextProperty(QStringLiteral("shortcutsModel"), &m_shortcutsModel);
    context->setContextProperty(QStringLiteral("dictionaryModel"), &m_dictionaryModel);
    context->setContextProperty(QStringLiteral("memoryModel"), &m_memoryModel);
    context->setContextProperty(QStringLiteral("stylesModel"), &m_stylesModel);
    context->setContextProperty(QStringLiteral("privacyModel"), &m_privacyModel);
    context->setContextProperty(QStringLiteral("usageModel"), &m_usageModel);
    context->setContextProperty(QStringLiteral("clipboardModel"), &m_clipboardModel);
    context->setContextProperty(QStringLiteral("heyKiviModel"), &m_heyKiviModel);
}

void addViewModels(kivi::ipc::Client &client, QQmlContext &context,
                   std::function<void(const QString &appearance)> appearanceChanged) {
    auto *models = new Models(client, &context);
    models->install(&context);
    if (client.role() == QLatin1String("pill"))
        models->openAnswerWindow(context);
    if (!appearanceChanged)
        return;
    auto *settings = models->settingsModel();
    const QString current = settings->appearance();
    QObject::connect(settings, &SettingsModel::changed, &context,
                     [settings, appearanceChanged, seen = current]() mutable {
                         const QString next = settings->appearance();
                         if (next == seen)
                             return;
                         seen = next;
                         appearanceChanged(next);
                     });
    appearanceChanged(current);
}

} // namespace kivi::ui
