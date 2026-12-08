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
#include <optional>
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
export inline constexpr const char* STORE_BACKUPS_DIRNAME = "backups";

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

export struct VirtualInfo {
    QString storePath;
    QString sourceName;
    std::optional<QString> backupName;

    [[nodiscard]] bool isBackup() const {
        return backupName.has_value();
    }

    [[nodiscard]] QString name() const {
        return isBackup() ? *backupName + separator + sourceName : sourceName;
    }

    [[nodiscard]] QString realPath() const {
        return isBackup()
            ? QStringList({ storePath, STORE_BACKUPS_DIRNAME, sourceName, *backupName }).join("/")
            : QStringList({ storePath, STORE_FILES_DIRNAME, sourceName }).join("/");
    }
};

#define filename static constexpr const char*

export class StoreManager {
public:
    filename METADATA_FILENAME = STORE_METADATA_FILENAME;
    filename FILES_DIRNAME = STORE_FILES_DIRNAME;
    filename BACKUPS_DIRNAME = STORE_BACKUPS_DIRNAME;

    void setStorePath(const QString& path);
    [[nodiscard]] QString storePath() const;

    bool create();
    [[nodiscard]] bool isValidStore() const;

    [[nodiscard]] SourceInfo getSource(const QString& name) const;

    bool createSource(const QString& name);
    bool createBackup(const QString& sourceName, const QString& backupName);
    bool loadBackup(const QString& sourceName, const QString& backupName);
    bool removeBackup(const QString& sourceName, const QString& backupName);

    [[nodiscard]] bool isBackupFile(const QString& virtualName) const;
    [[nodiscard]] QMap<QString, SourceInfo> scanSources() const;
    [[nodiscard]] QMap<QString, VirtualInfo> scanVirtuals() const;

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

bool StoreManager::createSource(const QString& name) {
    if (name.isEmpty() || name.contains(separator) || name.contains(u'/') || name.startsWith(u'.')) {
        critical(i18n("Invalid source name %1", name));
        return false;
    }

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
    if (backupName.isEmpty() || backupName.contains(separator)
        || backupName.contains(u'/') || backupName.startsWith(u'.')) {
        critical(i18n("Invalid backup name %1", backupName));
        return false;
    }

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

QMap<QString, VirtualInfo> StoreManager::scanVirtuals() const {
    QMap<QString, VirtualInfo> result;

    for (const SourceInfo& source : scanSources()) {
        const VirtualInfo current { m_storePath, source.name, std::nullopt };
        result.insert(current.name(), current);

        for (const BackupInfo& backup : source.backups) {
            const VirtualInfo item { m_storePath, source.name, backup.name };
            result.insert(item.name(), item);
        }
    }

    return result;
}

bool StoreManager::isBackupFile(const QString& virtualName) const {
    return scanVirtuals().value(virtualName).isBackup();
}


