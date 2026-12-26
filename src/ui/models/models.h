#pragma once

#include "ui/models/accountmodel.h"
#include "ui/models/clipboardmodel.h"
#include "ui/models/desktopmodel.h"
#include "ui/models/dictionarymodel.h"
#include "ui/models/historymodel.h"
#include "ui/models/memorymodel.h"
#include "ui/models/privacymodel.h"
#include "ui/models/recordmodel.h"
#include "ui/models/servicelink.h"
#include "ui/models/settingsmodel.h"
#include "ui/models/shortcutsmodel.h"
#include "ui/models/stylesmodel.h"
#include "ui/models/usagemodel.h"

#include <functional>

class QQmlContext;

namespace kivi::ui {

// The window's view models for one service connection.
class Models : public QObject {
    Q_OBJECT

public:
    explicit Models(kivi::ipc::Client &client, QObject *parent = nullptr);

    ServiceLink *serviceLink() { return &m_serviceLink; }
    AccountModel *accountModel() { return &m_accountModel; }
    RecordModel *recordModel() { return &m_recordModel; }
    SettingsModel *settingsModel() { return &m_settingsModel; }
    HistoryModel *historyModel() { return &m_historyModel; }
    ShortcutsModel *shortcutsModel() { return &m_shortcutsModel; }
    DictionaryModel *dictionaryModel() { return &m_dictionaryModel; }
    MemoryModel *memoryModel() { return &m_memoryModel; }
    StylesModel *stylesModel() { return &m_stylesModel; }
    PrivacyModel *privacyModel() { return &m_privacyModel; }
    UsageModel *usageModel() { return &m_usageModel; }
    ClipboardModel *clipboardModel() { return &m_clipboardModel; }
    DesktopModel *desktopModel() { return &m_desktopModel; }

    void install(QQmlContext *context);

private:
    ServiceLink m_serviceLink;
    AccountModel m_accountModel;
    RecordModel m_recordModel;
    SettingsModel m_settingsModel;
    HistoryModel m_historyModel;
    ShortcutsModel m_shortcutsModel;
    DictionaryModel m_dictionaryModel;
    MemoryModel m_memoryModel;
    StylesModel m_stylesModel;
    PrivacyModel m_privacyModel;
    UsageModel m_usageModel;
    ClipboardModel m_clipboardModel;
    DesktopModel m_desktopModel;
};

void addViewModels(kivi::ipc::Client &client, QQmlContext &context, std::function<void(const QString &appearance)> appearanceChanged = {});

} // namespace kivi::ui
