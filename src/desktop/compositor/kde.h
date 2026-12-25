#pragma once

#include "desktop/compositor/compositor.h"

#include <QDBusServiceWatcher>
#include <QTemporaryDir>

namespace kivi::desktop {

class OutputReport : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.prathamdby.kivi.OutputReport")

signals:
    void reported(const QString &name);

public slots:
    Q_SCRIPTABLE void Changed(const QString &name) { emit reported(name); }
};

class KdeCompositor : public Compositor {
    Q_OBJECT

public:
    KdeCompositor();
    ~KdeCompositor() override;

    QString focusedOutput() override { return m_output; }
    int cornerRadius() override { return 0; }

public slots:
    void onActiveOutput(const QString &name) { setOutput(name); }

private:
    void ask();
    void tryScript();
    void setOutput(const QString &name);

    OutputReport m_report;
    QDBusServiceWatcher m_watcher;
    QTemporaryDir m_directory;
    QString m_plugin;
    QString m_output;
    bool m_scriptLoaded = false;
};

} // namespace kivi::desktop
