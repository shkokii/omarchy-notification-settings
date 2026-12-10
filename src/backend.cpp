#include "backend.h"

#include <algorithm>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>

namespace {

constexpr qint64 kHourMs = 60LL * 60 * 1000;
constexpr qint64 kDayMs = 24LL * kHourMs;

QString defaultStateRoot() {
    const QString state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return state + QStringLiteral("/omarchy");
}

bool writeAtomic(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    if (file.write(bytes) != bytes.size())
        return false;
    return file.commit();
}

} // namespace

QStringList Backend::defaultApplicationRoots() {
    QStringList roots;
    // Same places the desktop looks for launchers: user first, then system,
    // then Flatpak exports. Later duplicates lose to the earlier Name=.
    const QStringList bases = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const QString &base : bases) {
        if (!base.isEmpty() && QDir(base).exists())
            roots << base;
    }
    const QString flatpak = QStringLiteral("/var/lib/flatpak/exports/share/applications");
    if (QDir(flatpak).exists() && !roots.contains(flatpak))
        roots << flatpak;
    return roots;
}

Backend::Backend(const QString &stateRoot, const QStringList &applicationsRoots, QObject *parent)
    : QObject(parent)
    , m_stateRoot(stateRoot.isEmpty() ? defaultStateRoot() : stateRoot)
    , m_historyDir(m_stateRoot + QStringLiteral("/notifications/history"))
    , m_quietPath(m_stateRoot + QStringLiteral("/notifications/quiet.json"))
    , m_prefsPath(m_stateRoot + QStringLiteral("/omnotify/prefs.json"))
{
    // Real runs (both args empty) scan the desktop's application dirs. Tests
    // pass a temp state root and either no app dirs, or an explicit list.
    if (!applicationsRoots.isEmpty())
        m_applicationRoots = applicationsRoots;
    else if (stateRoot.isEmpty())
        m_applicationRoots = defaultApplicationRoots();

    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { refresh(); });
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
        if (path == m_quietPath)
            loadQuiet();
        else
            refresh();
    });

    m_expireTimer = new QTimer(this);
    m_expireTimer->setInterval(30 * 1000);
    connect(m_expireTimer, &QTimer::timeout, this, [this] {
        expireTimedMutes();
        rebuildApps();
    });
    m_expireTimer->start();

    detectMuteCli();
    refresh();
}

Backend::~Backend() = default;

void Backend::setSelectedIndex(int index) {
    if (index < -1 || index >= m_apps.size())
        index = m_apps.isEmpty() ? -1 : qBound(0, index, m_apps.size() - 1);
    if (m_selectedIndex == index)
        return;
    m_selectedIndex = index;
    emit selectedIndexChanged();
    emit selectedAppChanged();
}

QVariantMap Backend::selectedApp() const {
    if (m_selectedIndex < 0 || m_selectedIndex >= m_apps.size())
        return {};
    return m_apps.at(m_selectedIndex).toMap();
}

void Backend::setFilter(const QString &filter) {
    if (m_filter == filter)
        return;
    m_filter = filter;
    emit filterChanged();
    rebuildApps();
}

int Backend::mutedCount() const {
    int n = 0;
    for (const auto &value : m_allApps) {
        const QString mode = value.toMap().value(QStringLiteral("mode")).toString();
        if (mode != QLatin1String("on"))
            ++n;
    }
    return n;
}

void Backend::refresh() {
    loadPrefs();
    loadQuiet();
    expireTimedMutes();
    watchSources();
    rebuildApps();
}

void Backend::watchSources() {
    if (QDir(m_historyDir).exists() && !m_watcher->directories().contains(m_historyDir))
        m_watcher->addPath(m_historyDir);
    if (QFile::exists(m_quietPath) && !m_watcher->files().contains(m_quietPath))
        m_watcher->addPath(m_quietPath);
    for (const QString &root : m_applicationRoots) {
        if (QDir(root).exists() && !m_watcher->directories().contains(root))
            m_watcher->addPath(root);
    }
}

QList<Backend::InstalledApp> Backend::scanInstalledApps() const {
    QList<InstalledApp> apps;
    QSet<QString> seenKeys;
    for (const QString &root : m_applicationRoots) {
        const QFileInfoList files = QDir(root).entryInfoList({QStringLiteral("*.desktop")}, QDir::Files);
        for (const QFileInfo &info : files) {
            QFile file(info.filePath());
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const QString text = QString::fromUtf8(file.readAll());
            if (!text.contains(QLatin1String("[Desktop Entry]")))
                continue;

            QString name;
            QString icon;
            QString type = QStringLiteral("Application");
            bool noDisplay = false;
            bool hidden = false;
            for (QString line : text.split('\n')) {
                line = line.trimmed();
                if (line.startsWith(QLatin1Char('#')) || line.isEmpty())
                    continue;
                if (line.startsWith(QLatin1Char('[')) && line != QLatin1String("[Desktop Entry]"))
                    break;
                const int eq = line.indexOf('=');
                if (eq <= 0)
                    continue;
                const QString key = line.left(eq);
                const QString value = line.mid(eq + 1);
                if (key == QLatin1String("Name") && name.isEmpty())
                    name = value.trimmed();
                else if (key == QLatin1String("Icon") && icon.isEmpty())
                    icon = value.trimmed();
                else if (key == QLatin1String("Type"))
                    type = value.trimmed();
                else if (key == QLatin1String("NoDisplay"))
                    noDisplay = value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
                else if (key == QLatin1String("Hidden"))
                    hidden = value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
            }
            if (noDisplay || hidden || type != QLatin1String("Application") || name.isEmpty())
                continue;

            const QString key = appKey(name);
            if (seenKeys.contains(key))
                continue;
            seenKeys.insert(key);

            InstalledApp app;
            app.name = name;
            app.icon = icon;
            app.desktopId = info.completeBaseName();
            apps.append(app);
        }
    }
    return apps;
}

void Backend::setMode(const QString &app, const QString &mode) {
    const QString key = appKey(app);
    if (key.isEmpty())
        return;

    Pref pref;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (mode == QLatin1String("hour")) {
        pref.mode = QStringLiteral("hour");
        pref.untilMs = now + kHourMs;
    } else if (mode == QLatin1String("day")) {
        pref.mode = QStringLiteral("day");
        pref.untilMs = now + kDayMs;
    } else if (mode == QLatin1String("always")) {
        pref.mode = QStringLiteral("always");
        pref.untilMs = 0;
    } else {
        pref.mode = QStringLiteral("on");
        pref.untilMs = 0;
    }

    setPref(key, pref);
    savePrefs();
    saveQuiet();

    // When omarchy-notification-mute exists (PR #18915), drive it for always and
    // timed mutes. Timed ones mute now and the expire timer turns them back on.
    if (m_muteEnforced) {
        if (pref.mode == QLatin1String("on"))
            runShell({QStringLiteral("notification"), QStringLiteral("mute"), app, QStringLiteral("off")});
        else
            runShell({QStringLiteral("notification"), QStringLiteral("mute"), app});
    }

    rebuildApps();
    setStatus(modeLabel(pref));
}

void Backend::toggleDoNotDisturb() {
    setDoNotDisturb(!m_doNotDisturb);
}

void Backend::setDoNotDisturb(bool on) {
    if (m_doNotDisturb == on) {
        // Still ask the shell, in case we drifted.
    } else {
        m_doNotDisturb = on;
        emit doNotDisturbChanged();
    }
    saveQuiet();
    runShell({QStringLiteral("toggle"), QStringLiteral("notification"), QStringLiteral("silencing"),
              on ? QStringLiteral("on") : QStringLiteral("off")});
    // Prefer the shell IPC when available so the bar indicator updates.
    runShell({QStringLiteral("shell"), QStringLiteral("-q"), QStringLiteral("notifications"),
              QStringLiteral("setDnd"), on ? QStringLiteral("on") : QStringLiteral("off")});
    setStatus(on ? tr("Notifications silenced") : tr("Notifications on"));
}

void Backend::openHistory() {
    if (!runShell({QStringLiteral("shell"), QStringLiteral("-q"), QStringLiteral("notifications"),
                   QStringLiteral("showHistory")}))
        setStatus(tr("Could not open notification history"));
}

void Backend::unmuteAll() {
    m_prefs.clear();
    savePrefs();
    saveQuiet();
    if (m_muteEnforced) {
        for (const auto &value : m_allApps) {
            const QString name = value.toMap().value(QStringLiteral("name")).toString();
            runShell({QStringLiteral("notification"), QStringLiteral("mute"), name, QStringLiteral("off")});
        }
    }
    rebuildApps();
    setStatus(tr("All apps unmuted"));
}

void Backend::selectNext() {
    if (m_apps.isEmpty())
        return;
    setSelectedIndex(m_selectedIndex < 0 ? 0 : (m_selectedIndex + 1) % m_apps.size());
}

void Backend::selectPrevious() {
    if (m_apps.isEmpty())
        return;
    if (m_selectedIndex <= 0)
        setSelectedIndex(m_apps.size() - 1);
    else
        setSelectedIndex(m_selectedIndex - 1);
}

void Backend::rebuildApps() {
    struct Row {
        QString name;
        QString icon;
        int count = 0;
        qint64 lastSeen = 0;
        bool installed = false;
    };
    QHash<QString, Row> byKey;

    for (const InstalledApp &installed : scanInstalledApps()) {
        const QString key = appKey(installed.name);
        Row &row = byKey[key];
        row.name = installed.name;
        row.icon = installed.icon;
        row.installed = true;
    }

    QDir dir(m_historyDir);
    const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files);
    for (const QFileInfo &info : files) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject())
            continue;
        const QJsonObject obj = doc.object();
        QString name = obj.value(QStringLiteral("app")).toString().trimmed();
        if (name.isEmpty())
            name = tr("Unknown");
        const QString key = appKey(name);
        Row &row = byKey[key];
        if (row.name.isEmpty())
            row.name = name;
        const QString icon = obj.value(QStringLiteral("appIcon")).toString();
        if (row.icon.isEmpty() && !icon.isEmpty())
            row.icon = icon;
        ++row.count;
        const qint64 ts = static_cast<qint64>(obj.value(QStringLiteral("timestamp")).toDouble());
        if (ts > row.lastSeen)
            row.lastSeen = ts;
    }

    // Keep prefs for apps that have not spoken yet, so a mute set by hand stays.
    for (auto it = m_prefs.begin(); it != m_prefs.end(); ++it) {
        if (!byKey.contains(it.key())) {
            Row row;
            row.name = it.key();
            byKey.insert(it.key(), row);
        }
    }

    QList<Row> rows = byKey.values();
    std::sort(rows.begin(), rows.end(), [this](const Row &a, const Row &b) {
        const bool aMuted = modeId(prefFor(appKey(a.name))) != QLatin1String("on");
        const bool bMuted = modeId(prefFor(appKey(b.name))) != QLatin1String("on");
        const bool aRecent = a.lastSeen > 0;
        const bool bRecent = b.lastSeen > 0;
        if (aRecent != bRecent)
            return aRecent;
        if (aRecent && bRecent && a.lastSeen != b.lastSeen)
            return a.lastSeen > b.lastSeen;
        if (aMuted != bMuted)
            return aMuted;
        return a.name.localeAwareCompare(b.name) < 0;
    });

    m_allApps.clear();
    for (const Row &row : rows) {
        const Pref pref = prefFor(appKey(row.name));
        QVariantMap map;
        map.insert(QStringLiteral("name"), row.name);
        map.insert(QStringLiteral("icon"), row.icon);
        map.insert(QStringLiteral("count"), row.count);
        map.insert(QStringLiteral("lastSeen"), row.lastSeen);
        map.insert(QStringLiteral("mode"), modeId(pref));
        map.insert(QStringLiteral("modeLabel"), modeLabel(pref));
        map.insert(QStringLiteral("until"), pref.untilMs);
        map.insert(QStringLiteral("muted"), modeId(pref) != QLatin1String("on"));
        map.insert(QStringLiteral("installed"), row.installed);
        m_allApps.append(map);
    }

    const QString needle = m_filter.trimmed();
    m_apps.clear();
    for (const QVariant &value : m_allApps) {
        const QVariantMap map = value.toMap();
        if (!needle.isEmpty() && !map.value(QStringLiteral("name")).toString().contains(needle, Qt::CaseInsensitive))
            continue;
        m_apps.append(map);
    }

    QString selectedName;
    if (m_selectedIndex >= 0 && m_selectedIndex < m_apps.size())
        selectedName = m_apps.at(m_selectedIndex).toMap().value(QStringLiteral("name")).toString();
    // Fall back to the previous selection's name from before the filter rebuild.
    if (selectedName.isEmpty() && m_selectedIndex >= 0) {
        // keep empty
    }

    int next = -1;
    if (!selectedName.isEmpty()) {
        for (int i = 0; i < m_apps.size(); ++i) {
            if (m_apps.at(i).toMap().value(QStringLiteral("name")).toString() == selectedName) {
                next = i;
                break;
            }
        }
    }
    if (next < 0 && !m_apps.isEmpty())
        next = 0;

    emit appsChanged();
    if (m_selectedIndex != next) {
        m_selectedIndex = next;
        emit selectedIndexChanged();
    }
    emit selectedAppChanged();

    if (m_allApps.isEmpty())
        setStatus(tr("No apps found yet"));
    else if (shellMuteSupported())
        setStatus(tr("%1 apps · %2 muted · filter to find one")
                      .arg(m_allApps.size())
                      .arg(mutedCount()));
    else
        setStatus(tr("%1 apps · %2 muted · run bin/install-shell-mute so mutes are enforced")
                      .arg(m_allApps.size())
                      .arg(mutedCount()));
}

void Backend::loadPrefs() {
    m_prefs.clear();
    QFile file(m_prefsPath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return;
    const QJsonObject apps = doc.object().value(QStringLiteral("apps")).toObject();
    for (auto it = apps.begin(); it != apps.end(); ++it) {
        const QJsonObject obj = it.value().toObject();
        Pref pref;
        pref.mode = obj.value(QStringLiteral("mode")).toString(QStringLiteral("on"));
        pref.untilMs = static_cast<qint64>(obj.value(QStringLiteral("until")).toDouble());
        if (pref.mode != QLatin1String("always") && pref.mode != QLatin1String("hour")
            && pref.mode != QLatin1String("day")) {
            // Older shape used "until"; treat remaining time as a day mute.
            if (pref.mode == QLatin1String("until") && pref.untilMs > QDateTime::currentMSecsSinceEpoch())
                pref.mode = QStringLiteral("day");
            else
                pref.mode = QStringLiteral("on");
        }
        m_prefs.insert(appKey(it.key()), pref);
    }
}

void Backend::savePrefs() const {
    QJsonObject apps;
    for (auto it = m_prefs.begin(); it != m_prefs.end(); ++it) {
        if (it.value().mode == QLatin1String("on"))
            continue;
        QJsonObject obj;
        obj.insert(QStringLiteral("mode"), it.value().mode);
        if (it.value().mode == QLatin1String("hour") || it.value().mode == QLatin1String("day"))
            obj.insert(QStringLiteral("until"), it.value().untilMs);
        apps.insert(it.key(), obj);
    }
    QJsonObject root;
    root.insert(QStringLiteral("apps"), apps);
    writeAtomic(m_prefsPath, QJsonDocument(root).toJson(QJsonDocument::Indented));
}

void Backend::loadQuiet() {
    QFile file(m_quietPath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return;
    const QJsonObject obj = doc.object();
    const bool dnd = obj.value(QStringLiteral("dnd")).toBool();
    if (dnd != m_doNotDisturb) {
        m_doNotDisturb = dnd;
        emit doNotDisturbChanged();
    }

    // Merge always-muted names from quiet.json when present (PR #18915 shape).
    const QJsonArray muted = obj.value(QStringLiteral("muted")).toArray();
    for (const QJsonValue &value : muted) {
        const QString key = appKey(value.toString());
        if (key.isEmpty())
            continue;
        Pref pref = prefFor(key);
        if (pref.mode == QLatin1String("on")) {
            pref.mode = QStringLiteral("always");
            m_prefs.insert(key, pref);
        }
    }

    const QJsonObject until = obj.value(QStringLiteral("muted_until")).toObject();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = until.begin(); it != until.end(); ++it) {
        const QString key = appKey(it.key());
        const qint64 stamp = static_cast<qint64>(it.value().toDouble());
        if (key.isEmpty() || stamp <= now)
            continue;
        Pref pref = prefFor(key);
        if (pref.mode == QLatin1String("hour") || pref.mode == QLatin1String("day")) {
            pref.untilMs = stamp;
        } else {
            pref.mode = stamp - now <= kHourMs + 60 * 1000 ? QStringLiteral("hour") : QStringLiteral("day");
            pref.untilMs = stamp;
        }
        m_prefs.insert(key, pref);
    }
}

void Backend::saveQuiet() const {
    QJsonObject obj;
    // Preserve unknown keys so a future shell format is not wiped.
    {
        QFile file(m_quietPath);
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
            if (doc.isObject())
                obj = doc.object();
        }
    }

    obj.insert(QStringLiteral("dnd"), m_doNotDisturb);

    QJsonArray muted;
    QJsonObject mutedUntil;
    for (auto it = m_prefs.begin(); it != m_prefs.end(); ++it) {
        if (it.value().mode == QLatin1String("always")) {
            muted.append(it.key());
        } else if ((it.value().mode == QLatin1String("hour") || it.value().mode == QLatin1String("day"))
                   && it.value().untilMs > 0) {
            muted.append(it.key());
            mutedUntil.insert(it.key(), it.value().untilMs);
        }
    }
    obj.insert(QStringLiteral("muted"), muted);
    obj.insert(QStringLiteral("muted_until"), mutedUntil);

    writeAtomic(m_quietPath, QJsonDocument(obj).toJson(QJsonDocument::Indented) + '\n');
    if (QFile::exists(m_quietPath) && m_watcher && !m_watcher->files().contains(m_quietPath))
        const_cast<Backend *>(this)->m_watcher->addPath(m_quietPath);
}

void Backend::expireTimedMutes() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QStringList expired;
    for (auto it = m_prefs.begin(); it != m_prefs.end();) {
        if ((it.value().mode == QLatin1String("hour") || it.value().mode == QLatin1String("day"))
            && it.value().untilMs <= now) {
            expired << it.key();
            it = m_prefs.erase(it);
        } else {
            ++it;
        }
    }
    if (expired.isEmpty())
        return;
    savePrefs();
    saveQuiet();
    if (m_muteEnforced) {
        for (const QString &name : expired)
            runShell({QStringLiteral("notification"), QStringLiteral("mute"), name, QStringLiteral("off")});
    }
}

Backend::Pref Backend::prefFor(const QString &key) const {
    return m_prefs.value(key);
}

void Backend::setPref(const QString &key, const Pref &pref) {
    if (pref.mode == QLatin1String("on"))
        m_prefs.remove(key);
    else
        m_prefs.insert(key, pref);
}

QString Backend::appKey(const QString &name) {
    return name.trimmed().toLower();
}

QString Backend::modeId(const Pref &pref) const {
    if (pref.mode == QLatin1String("always"))
        return QStringLiteral("always");
    if ((pref.mode == QLatin1String("hour") || pref.mode == QLatin1String("day"))
        && pref.untilMs > QDateTime::currentMSecsSinceEpoch())
        return pref.mode;
    return QStringLiteral("on");
}

QString Backend::modeLabel(const Pref &pref) const {
    const QString id = modeId(pref);
    if (id == QLatin1String("always"))
        return tr("Always muted");
    if (id == QLatin1String("hour") || id == QLatin1String("day")) {
        const QDateTime when = QDateTime::fromMSecsSinceEpoch(pref.untilMs);
        return tr("Muted until %1").arg(QLocale().toString(when, QLocale::ShortFormat));
    }
    return tr("Notifications on");
}

void Backend::setStatus(const QString &message) {
    if (m_statusMessage == message)
        return;
    m_statusMessage = message;
    emit statusMessageChanged();
}

void Backend::detectMuteCli() {
    const bool was = m_muteEnforced;
    m_muteEnforced = !QStandardPaths::findExecutable(QStringLiteral("omarchy-notification-mute")).isEmpty();
    if (m_muteEnforced != was)
        emit muteEnforcedChanged();
    // Prefer a concrete count after rebuildApps(); this is only the boot note.
    if (m_muteEnforced)
        setStatus(tr("Per-app mute CLI is available on this system"));
}

bool Backend::shellMuteSupported() const {
    if (m_muteEnforced)
        return true;
    // The user's cloned notifications plugin must include muteReason().
    const QString plugins = QDir::homePath() + QStringLiteral("/.config/omarchy/plugins");
    const QFileInfoList dirs = QDir(plugins).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &dir : dirs) {
        const QString logic = dir.filePath() + QStringLiteral("/NotificationLogic.js");
        QFile file(logic);
        if (file.open(QIODevice::ReadOnly)
            && file.readAll().contains("function muteReason"))
            return true;
        const QString delivery = dir.filePath() + QStringLiteral("/Delivery.js");
        QFile deliveryFile(delivery);
        if (deliveryFile.open(QIODevice::ReadOnly)
            && deliveryFile.readAll().contains("mutedApps"))
            return true;
    }
    return false;
}

bool Backend::runShell(const QStringList &args, QString *stdoutText) const {
    const QString omarchy = QStandardPaths::findExecutable(QStringLiteral("omarchy"));
    if (omarchy.isEmpty())
        return false;
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(omarchy, args);
    if (!process.waitForFinished(5000)) {
        process.kill();
        return false;
    }
    if (stdoutText)
        *stdoutText = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}
