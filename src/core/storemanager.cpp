module;
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <KLocalizedString>

#include <algorithm>
#include <ranges>

export module StoreManager;

// Qt 优先的日志函数：保留 qInfo/qWarning/qCritical 等 Qt 设施。
export void warn(const QString& message);
export void information(const QString& message);
export void critical(const QString& message);

void warn(const QString& message) { qWarning().noquote() << message; }
void information(const QString& message) { qInfo().noquote() << message; }
void critical(const QString& message) { qCritical().noquote() << message; }

export inline constexpr QStringView separator = u" - ";
export inline constexpr const char* STORE_METADATA_FILENAME = ".clericum-store";
export inline constexpr const char* STORE_FILES_DIRNAME = "files";

export struct BackupInfo {
    QString name;
    QString fullPath;
    QFileInfo fileInfo;
};

export struct SourceInfo {
    QString name;
    QString currentPath;
    QString backupsPath;
    QList<BackupInfo> backups;
};

#define filename static constexpr const char*

export class StoreManager {
public:
    filename METADATA_FILENAME = ".clericum-store";
    filename FILES_DIRNAME = "files";
    filename BACKUPS_DIRNAME = "backups";

    void setStorePath(const QString& path);
    [[nodiscard]] QString storePath() const;

    bool create();
    [[nodiscard]] bool isValidStore() const;

    [[nodiscard]] SourceInfo getSource(const QString& name) const;
    [[nodiscard]] QString getCurrentPath(const QString& name) const;

    bool createSource(const QString& name);
    bool createBackup(const QString& sourceName, const QString& backupName);
    bool loadBackup(const QString& sourceName, const QString& backupName);
    bool removeBackup(const QString& sourceName, const QString& backupName);

    [[nodiscard]] bool sourceExists(const QString& name) const;
    [[nodiscard]] QMap<QString, QString> getFlatFileList() const;

    [[nodiscard]] bool parseVirtualName(const QString& virtualName,
        QString& actualSourceName,
        bool& isBackup) const;
    [[nodiscard]] QString resolveRealPath(const QString& virtualName) const;
    [[nodiscard]] bool isBackupFile(const QString& virtualName) const;
    [[nodiscard]] QMap<QString, SourceInfo> scanSources() const;

private:
    QString m_storePath;
};

void StoreManager::setStorePath(const QString& path) {
    m_storePath = path;
}

QString StoreManager::storePath() const {
    return m_storePath;
}

bool StoreManager::create() {
    QDir dir(m_storePath);

    if (dir.exists()) {
        warn(i18n("Path %1 already exists", m_storePath));
    } else if (!dir.mkpath(".")) {
        critical(i18n("Failed to create directory %1", m_storePath));
        return false;
    }

    const QString markerFilePath = QStringList({ m_storePath, METADATA_FILENAME }).join("/");
    QFile markerFile(markerFilePath);
    if (!markerFile.open(QIODevice::WriteOnly)) {
        critical(i18n("Failed to create marker file %1", markerFilePath));
        return false;
    }
    markerFile.close();

    const QString filesDir = QStringList({ m_storePath, FILES_DIRNAME }).join("/");
    const QString backupsDir = QStringList({ m_storePath, BACKUPS_DIRNAME }).join("/");
    if (!dir.mkpath(filesDir)) {
        critical(i18n("Failed to create files directory"));
        return false;
    }
    if (!dir.mkpath(backupsDir)) {
        critical(i18n("Failed to create backups directory"));
        return false;
    }

    return isValidStore();
}

bool StoreManager::isValidStore() const {
    const QFileInfo info(m_storePath);
    if (!info.exists() || !info.isDir()) {
        critical(i18n("Not a dir"));
        return false;
    }

    const QString metaFilePath = QStringList({ m_storePath, METADATA_FILENAME }).join("/");
    const QFileInfo metaFile(metaFilePath);
    if (!metaFile.exists() || !metaFile.isFile()) {
        critical(i18n("No metafile"));
        return false;
    }

    const QString filesDirPath = QStringList({ m_storePath, FILES_DIRNAME }).join("/");
    const QFileInfo filesDir(filesDirPath);
    const QString backupsDirPath = QStringList({ m_storePath, BACKUPS_DIRNAME }).join("/");
    const QFileInfo backupsDir(backupsDirPath);
    const bool filesAndBackups = filesDir.exists() && filesDir.isDir()
        && backupsDir.exists() && backupsDir.isDir();
    if (!filesAndBackups) {
        critical(i18n("No or invaild files or backups folder"));
    }
    return filesAndBackups;
}

QMap<QString, SourceInfo> StoreManager::scanSources() const {
    QMap<QString, SourceInfo> result;

    if (!isValidStore()) {
        return result;
    }

    const QString filesDirPath = QStringList({ m_storePath, FILES_DIRNAME }).join("/");
    QDir filesDir(filesDirPath);
    if (!filesDir.exists()) {
        return result;
    }

    for (const QString& entry : filesDir.entryList(QDir::Files)) {
        if (entry == METADATA_FILENAME) {
            continue;
        }

        SourceInfo sourceInfo;
        sourceInfo.name = entry;
        sourceInfo.currentPath = QStringList({ m_storePath, FILES_DIRNAME, entry }).join("/");
        sourceInfo.backupsPath = QStringList({ m_storePath, BACKUPS_DIRNAME, entry }).join("/");

        const QDir backupsDir(sourceInfo.backupsPath);
        if (backupsDir.exists()) {
            for (const QString& backupEntry : backupsDir.entryList(QDir::Files)) {
                BackupInfo backupInfo;
                backupInfo.name = backupEntry;
                backupInfo.fullPath = QStringList({ sourceInfo.backupsPath, backupEntry }).join("/");
                sourceInfo.backups.append(backupInfo);
            }
        }

        result.insert(entry, sourceInfo);
    }

    return result;
}

SourceInfo StoreManager::getSource(const QString& name) const {
    return scanSources().value(name);
}

QString StoreManager::getCurrentPath(const QString& name) const {
    return getSource(name).currentPath;
}

bool StoreManager::createSource(const QString& name) {
    const QString filesDirPath = QStringList({ m_storePath, FILES_DIRNAME }).join("/");
    const QString filePath = QStringList({ filesDirPath, name }).join("/");
    const QString backupsDirPath = QStringList({ m_storePath, BACKUPS_DIRNAME, name }).join("/");

    QDir dir;
    if (!dir.exists(filesDirPath) && !dir.mkpath(filesDirPath)) {
        critical(i18n("Failed to create files directory %1", filesDirPath));
        return false;
    }

    QFile currentFile(filePath);
    if (!currentFile.open(QIODevice::WriteOnly)) {
        critical(i18n("Failed to create source file %1", filePath));
        return false;
    }
    currentFile.close();

    if (!dir.mkpath(backupsDirPath)) {
        critical(i18n("Failed to create backups directory %1", backupsDirPath));
        return false;
    }

    return true;
}

bool StoreManager::createBackup(const QString& sourceName, const QString& backupName) {
    const SourceInfo sourceInfo = getSource(sourceName);
    if (sourceInfo.currentPath.isEmpty()) {
        critical(i18n("Source %1 not found", sourceName));
        return false;
    }

    QDir dir;
    dir.mkpath(sourceInfo.backupsPath);

    const QString backupPath = QStringList({ sourceInfo.backupsPath, backupName }).join("/");
    if (!QFile::copy(sourceInfo.currentPath, backupPath)) {
        critical(i18n("Failed to create backup at %1", backupPath));
        return false;
    }

    return true;
}

bool StoreManager::removeBackup(const QString& sourceName, const QString& backupName) {
    SourceInfo sourceInfo = getSource(sourceName);
    if (sourceInfo.currentPath.isEmpty()) {
        critical(i18n("Source %1 not found", sourceName));
        return false;
    }

    const auto it = std::ranges::find_if(sourceInfo.backups,
        [&backupName](const BackupInfo& backup) { return backup.name == backupName; });
    if (it != sourceInfo.backups.end()) {
        if (QFile::remove(it->fullPath)) {
            return true;
        }
        critical(i18n("Failed to remove backup file %1", it->fullPath));
        return false;
    }

    critical(i18n("Backup %1 not found", backupName));
    return false;
}

bool StoreManager::loadBackup(const QString& sourceName, const QString& backupName) {
    const SourceInfo sourceInfo = getSource(sourceName);
    if (sourceInfo.currentPath.isEmpty()) {
        critical(i18n("Source %1 not found", sourceName));
        return false;
    }

    const auto backup = std::ranges::find_if(sourceInfo.backups,
        [&backupName](const BackupInfo& item) { return item.name == backupName; });
    if (backup == sourceInfo.backups.end()) {
        critical(i18n("Backup %1 not found", backupName));
        return false;
    }

    QFile::remove(sourceInfo.currentPath);
    if (!QFile::copy(backup->fullPath, sourceInfo.currentPath)) {
        critical(i18n("Failed to load backup %1 to current %2", backup->fullPath, sourceInfo.currentPath));
        return false;
    }

    return true;
}

bool StoreManager::sourceExists(const QString& name) const {
    return scanSources().contains(name);
}

QMap<QString, QString> StoreManager::getFlatFileList() const {
    QMap<QString, QString> result;

    for (const SourceInfo& sourceInfo : scanSources().values()) {
        if (QFileInfo::exists(sourceInfo.currentPath)) {
            result.insert(sourceInfo.name, sourceInfo.currentPath);
        }

        for (const BackupInfo& backup : sourceInfo.backups) {
            result.insert(backup.name + separator + sourceInfo.name, backup.fullPath);
        }
    }

    return result;
}

bool StoreManager::parseVirtualName(const QString& virtualName,
    QString& actualSourceName,
    bool& isBackup) const {
    const QStringList sourceNames = scanSources().keys();
    QString longestMatch;

    for (const QString& sourceName : sourceNames) {
        const QString prefix = QStringLiteral(" - %1").arg(sourceName);
        if (!virtualName.endsWith(prefix)) {
            continue;
        }

        const QString backupName = virtualName.left(virtualName.length() - prefix.length());
        if (backupName.isEmpty() || backupName.contains(separator)) {
            continue;
        }
        if (prefix.length() > longestMatch.length()) {
            longestMatch = prefix;
            actualSourceName = sourceName;
            isBackup = true;
        }
    }

    if (!longestMatch.isEmpty()) {
        return true;
    }

    if (sourceNames.contains(virtualName)) {
        actualSourceName = virtualName;
        isBackup = false;
        return true;
    }

    return false;
}

QString StoreManager::resolveRealPath(const QString& virtualName) const {
    QString sourceName;
    bool isBackup = false;

    if (parseVirtualName(virtualName, sourceName, isBackup)) {
        return getSource(sourceName).currentPath;
    }

    return QString();
}

bool StoreManager::isBackupFile(const QString& virtualName) const {
    QString sourceName;
    bool isBackup = false;

    return parseVirtualName(virtualName, sourceName, isBackup) && isBackup;
}


