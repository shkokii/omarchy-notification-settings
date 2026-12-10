#pragma once

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class QFileSystemWatcher;
class QTimer;

// Per-app notification prefs for Omarchy. Modes: on, hour, day, always.
// Stored under stateDir/omnotify/prefs.json. Always-mute and timed-mute names
// are mirrored into notifications/quiet.json (`muted` / `muted_until`) so they
// line up with omacom/omarchy#18915 once that lands.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(int selectedIndex READ selectedIndex WRITE setSelectedIndex NOTIFY selectedIndexChanged)
    Q_PROPERTY(QVariantMap selectedApp READ selectedApp NOTIFY selectedAppChanged)
    Q_PROPERTY(bool doNotDisturb READ doNotDisturb NOTIFY doNotDisturbChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool muteEnforced READ muteEnforced NOTIFY muteEnforcedChanged)
    Q_PROPERTY(int mutedCount READ mutedCount NOTIFY appsChanged)

public:
    // Paths default to XDG state under omarchy/. Tests pass a temp root.
    // applicationsRoots overrides the usual share/applications directories.
    explicit Backend(const QString &stateRoot = QString(),
                     const QStringList &applicationsRoots = {},
                     QObject *parent = nullptr);
    ~Backend() override;

    QVariantList apps() const { return m_apps; }
    int selectedIndex() const { return m_selectedIndex; }
    void setSelectedIndex(int index);
    QVariantMap selectedApp() const;
    bool doNotDisturb() const { return m_doNotDisturb; }
    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);
    QString statusMessage() const { return m_statusMessage; }
    bool muteEnforced() const { return m_muteEnforced; }
    int mutedCount() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setMode(const QString &app, const QString &mode);
    Q_INVOKABLE void toggleDoNotDisturb();
    Q_INVOKABLE void setDoNotDisturb(bool on);
    Q_INVOKABLE void openHistory();
    Q_INVOKABLE void unmuteAll();
    Q_INVOKABLE void selectNext();
    Q_INVOKABLE void selectPrevious();

signals:
    void appsChanged();
    void selectedIndexChanged();
    void selectedAppChanged();
    void doNotDisturbChanged();
    void filterChanged();
    void statusMessageChanged();
    void muteEnforcedChanged();

private:
    struct Pref {
        QString mode = QStringLiteral("on"); // on | hour | day | always
        qint64 untilMs = 0;
    };

    struct InstalledApp {
        QString name;
        QString icon;
        QString desktopId;
    };

    void rebuildApps();
    void loadPrefs();
    void savePrefs() const;
    void loadQuiet();
    void saveQuiet() const;
    void expireTimedMutes();
    void watchSources();
    QList<InstalledApp> scanInstalledApps() const;
    Pref prefFor(const QString &key) const;
    void setPref(const QString &key, const Pref &pref);
    static QString appKey(const QString &name);
    QString modeLabel(const Pref &pref) const;
    QString modeId(const Pref &pref) const;
    void setStatus(const QString &message);
    void detectMuteCli();
    bool shellMuteSupported() const;
    bool runShell(const QStringList &args, QString *stdoutText = nullptr) const;
    static QStringList defaultApplicationRoots();

    QString m_stateRoot;
    QString m_historyDir;
    QString m_quietPath;
    QString m_prefsPath;
    QStringList m_applicationRoots;
    QVariantList m_apps;
    QVariantList m_allApps;
    QHash<QString, Pref> m_prefs;
    int m_selectedIndex = -1;
    bool m_doNotDisturb = false;
    QString m_filter;
    QString m_statusMessage;
    bool m_muteEnforced = false;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_expireTimer = nullptr;
};
