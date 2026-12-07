/**
 * @file clericumfuse.cpp
 * @brief ClericumFuse 类实现
 */

module;
#define FUSE_USE_VERSION 30
#include <fuse3/fuse.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QString>

#include <KLocalizedString>

#include <algorithm>
#include <functional>
#include <cstring>
#include <ranges>
#include <span>
#include <utility>

export module ClericumFuse;

import StoreManager;

export inline constexpr const char* MOUNT_MARKER_FILE = ".clericum-mount";

export class ClericumFuse {
public:
    ClericumFuse() {
        s_instance = this;
    }
    ~ClericumFuse() {
        if (s_instance == this) {
            s_instance = nullptr;
        }
    }
    void setErrorHandler(std::function<void(const QString&)> handler);

    void setStorePath(const QString& path);
    [[nodiscard]] QString storePath() const;

    void setMountPath(const QString& path);
    [[nodiscard]] QString mountPath() const;

    [[nodiscard]] bool mount();

    static int fuseGetattr(const char* path, struct ::stat* stbuf, fuse_file_info* fi);
    static int fuseAccess(const char* path, int mask);
    static int fuseReaddir(const char* path, void* buf, fuse_fill_dir_t filler,
        off_t offset, fuse_file_info* fi, fuse_readdir_flags flags);
    static int fuseOpen(const char* path, fuse_file_info* fi);
    static int fuseRead(const char* path, char* buf, size_t size,
        off_t offset, fuse_file_info* fi);
    static int fuseWrite(const char* path, const char* buf, size_t size,
        off_t offset, fuse_file_info* fi);
    static int fuseCreate(const char* path, mode_t mode, fuse_file_info* fi);
    static int fuseUnlink(const char* path);
    static int fuseRename(const char* from, const char* to, unsigned int flags);

private:
    void reportError(const QString& error);

    [[nodiscard]] StoreManager storeManager() const {
        StoreManager manager;
        manager.setStorePath(m_storePath);
        return manager;
    }

    void refreshFileList() {
        m_fileList = storeManager().getFlatFileList();
    }

    [[nodiscard]] inline const QMap<QString, QString>& getFileList() const {
        return m_fileList;
    }

    static ClericumFuse* s_instance;
    QString m_storePath;
    QString m_mountPath;
    QMap<QString, QString> m_fileList;
    std::function<void(const QString&)> m_errorHandler;
};

// 静态成员初始化
ClericumFuse* ClericumFuse::s_instance = nullptr;

void ClericumFuse::setErrorHandler(std::function<void(const QString&)> handler) {
    m_errorHandler = std::move(handler);
}

void ClericumFuse::reportError(const QString& error) {
    critical(error);
    if (m_errorHandler) {
        m_errorHandler(error);
    }
}

void ClericumFuse::setStorePath(const QString& path) {
    m_storePath = path;
}

QString ClericumFuse::storePath() const {
    return m_storePath;
}

void ClericumFuse::setMountPath(const QString& path) {
    m_mountPath = path;
}

QString ClericumFuse::mountPath() const {
    return m_mountPath;
}

// FUSE 操作结构体（按 fuse_operations 定义顺序）
static fuse_operations clericFuseOps = {
    .getattr = ClericumFuse::fuseGetattr,
    .unlink = ClericumFuse::fuseUnlink,
    .rename = ClericumFuse::fuseRename,
    .open = ClericumFuse::fuseOpen,
    .read = ClericumFuse::fuseRead,
    .write = ClericumFuse::fuseWrite,
    .readdir = ClericumFuse::fuseReaddir,
    .access = ClericumFuse::fuseAccess,
    .create = ClericumFuse::fuseCreate,
};

bool ClericumFuse::mount() {
    if (storePath().isEmpty()) {
        reportError(i18n("Store path not set"));
        return false;
    }

    if (m_mountPath.isEmpty()) {
        reportError(i18n("Mount path not set"));
        return false;
    }

    if (!storeManager().isValidStore()) {
        reportError(i18n("Invalid store %1", storePath()));
        return false;
    }

    // 创建挂载点目录
    QDir mountDir(m_mountPath);
    if (!mountDir.exists() && !mountDir.mkpath(".")) {
        reportError(i18n("Failed to create mount directory %1", m_mountPath));
        return false;
    }

    // 刷新文件列表
    refreshFileList();
    information(i18n("Mounted %1 at %2", storePath(), mountPath()));

    // FUSE 参数 - 不使用调试模式 (-d)，fuse_main 会自动后台运行
    fuse_args args = FUSE_ARGS_INIT(0, nullptr);
    fuse_opt_add_arg(&args, _PROJECT_NAME);
    fuse_opt_add_arg(&args, m_mountPath.toUtf8().data());

    // 在当前线程运行 FUSE 主循环
    // 不使用 -d 参数时，fuse_main 会自动守护进程化并在后台运行
    const int ret = fuse_main(args.argc, args.argv, &clericFuseOps, nullptr);
    if (ret != 0) {
        reportError(i18n("FUSE exited with code %1", ret));
        return false;
    }

    return true;
}

int ClericumFuse::fuseGetattr(const char* path, struct ::stat* stbuf, fuse_file_info* fi) {
    Q_UNUSED(fi);

    if (!s_instance) {
        return -ENOENT;
    }

    std::memset(stbuf, 0, sizeof(struct ::stat));

    QString pathStr = QString::fromUtf8(path);
    if (pathStr == "/") {
        stbuf->st_mode = S_IFDIR | 0755;
        stbuf->st_nlink = 2;
        return 0;
    }

    pathStr = pathStr.mid(1);
    if (pathStr == MOUNT_MARKER_FILE) {
        const QByteArray storePathData = s_instance->storePath().toUtf8();
        stbuf->st_mode = S_IFREG | 0444;
        stbuf->st_nlink = 1;
        stbuf->st_size = storePathData.size();
        stbuf->st_mtime = QDateTime::currentSecsSinceEpoch();
        stbuf->st_atime = stbuf->st_mtime;
        stbuf->st_ctime = stbuf->st_mtime;
        return 0;
    }

    const QString realPath = s_instance->getFileList().value(pathStr);
    if (realPath.isEmpty()) {
        return -ENOENT;
    }

    const QFileInfo fileInfo(realPath);
    if (!fileInfo.exists()) {
        return -ENOENT;
    }

    stbuf->st_mode = S_IFREG | 0644;
    stbuf->st_nlink = 1;
    stbuf->st_size = static_cast<off_t>(fileInfo.size());
    stbuf->st_mtime = fileInfo.lastModified().toSecsSinceEpoch();
    stbuf->st_atime = fileInfo.lastRead().toSecsSinceEpoch();
    stbuf->st_ctime = fileInfo.lastModified().toSecsSinceEpoch();
    return 0;
}

int ClericumFuse::fuseUnlink(const char* path) {
    if (!s_instance) {
        return -ENOENT;
    }

    QString pathStr = QString::fromUtf8(path).mid(1);
    if (pathStr == MOUNT_MARKER_FILE) {
        return -EACCES;
    }

    const QString realPath = s_instance->getFileList().value(pathStr);
    if (realPath.isEmpty()) {
        return -ENOENT;
    }

    const StoreManager manager = s_instance->storeManager();
    if (manager.isBackupFile(pathStr)) {
        return -EACCES;
    }

    const SourceInfo sourceInfo = manager.getSource(pathStr);
    if (sourceInfo.name.isEmpty()) {
        return -ENOENT;
    }

    if (!QFile(sourceInfo.currentPath).remove()) {
        return -EIO;
    }

    s_instance->refreshFileList();
    return 0;
}

int ClericumFuse::fuseAccess(const char* path, int mask) {
    Q_UNUSED(mask);

    if (!s_instance) {
        return -ENOENT;
    }

    QString pathStr = QString::fromUtf8(path);
    if (pathStr == "/") {
        return 0;
    }

    pathStr = pathStr.mid(1);
    if (pathStr == MOUNT_MARKER_FILE) {
        return 0;
    }

    const QString realPath = s_instance->getFileList().value(pathStr);
    if (realPath.isEmpty() || !QFileInfo::exists(realPath)) {
        return -ENOENT;
    }

    return 0;
}

int ClericumFuse::fuseReaddir(const char* path, void* buf, fuse_fill_dir_t filler,
    off_t offset, fuse_file_info* fi, fuse_readdir_flags flags) {
    Q_UNUSED(offset);
    Q_UNUSED(fi);
    Q_UNUSED(flags);

    if (!s_instance) {
        return -ENOENT;
    }

    if (QString::fromUtf8(path) != "/") {
        return -ENOENT;
    }

    const auto dirFlags = static_cast<fuse_fill_dir_flags>(0);
    filler(buf, ".", nullptr, 0, dirFlags);
    filler(buf, "..", nullptr, 0, dirFlags);
    filler(buf, MOUNT_MARKER_FILE, nullptr, 0, dirFlags);

    for (const QString& virtualPath : s_instance->getFileList().keys()) {
        filler(buf, qPrintable(virtualPath), nullptr, 0, dirFlags);
    }

    return 0;
}

int ClericumFuse::fuseOpen(const char* path, fuse_file_info* fi) {
    if (!s_instance) {
        return -ENOENT;
    }

    const QString pathStr = QString::fromUtf8(path).mid(1);
    if (pathStr == MOUNT_MARKER_FILE) {
        if ((fi->flags & O_ACCMODE) != O_RDONLY) {
            return -EACCES;
        }
        return 0;
    }

    return s_instance->getFileList().value(pathStr).isEmpty() ? -ENOENT : 0;
}

int ClericumFuse::fuseRead(const char* path, char* buf, size_t size,
    off_t offset, fuse_file_info* fi) {
    Q_UNUSED(fi);

    if (!s_instance) {
        return -ENOENT;
    }

    const QString pathStr = QString::fromUtf8(path).mid(1);
    const std::span<char> outBuf(buf, size);

    if (pathStr == MOUNT_MARKER_FILE) {
        const QByteArray storePathData = s_instance->storePath().toUtf8();
        if (offset < storePathData.size()) {
            const qint64 avail = qMin(storePathData.size() - offset,
                static_cast<qint64>(outBuf.size()));
            std::ranges::copy(storePathData.constData() + offset,
                storePathData.constData() + offset + avail,
                outBuf.data());
            return static_cast<int>(avail);
        }
        return 0;
    }

    const QString realPath = s_instance->getFileList().value(pathStr);
    if (realPath.isEmpty()) {
        return -ENOENT;
    }

    QFile file(realPath);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(offset)) {
        return -EIO;
    }

    const qint64 bytesRead = file.read(outBuf.data(), outBuf.size());
    file.close();
    return static_cast<int>(bytesRead);
}

int ClericumFuse::fuseWrite(const char* path, const char* buf, size_t size,
    off_t offset, fuse_file_info* fi) {
    Q_UNUSED(fi);

    if (!s_instance) {
        return -ENOENT;
    }

    const QString pathStr = QString::fromUtf8(path).mid(1);
    const std::span<const char> inBuf(buf, size);

    const StoreManager manager = s_instance->storeManager();
    QString realPath;
    if (manager.isBackupFile(pathStr)) {
        realPath = manager.resolveRealPath(pathStr);
        if (!QFile::remove(realPath)) {
            return -EIO;
        }
        if (!QFile::copy(s_instance->getFileList().value(pathStr), realPath)) {
            return -EIO;
        }
    } else {
        realPath = s_instance->getFileList().value(pathStr);
    }

    if (realPath.isEmpty()) {
        return -ENOENT;
    }

    QFile file(realPath);
    if (!file.open(QIODevice::ReadWrite)) {
        return -EIO;
    }
    if (!file.seek(offset)) {
        file.close();
        return -EIO;
    }

    const qint64 bytesWritten = file.write(inBuf.data(), inBuf.size());
    file.close();
    return static_cast<int>(bytesWritten);
}

int ClericumFuse::fuseCreate(const char* path, mode_t mode, fuse_file_info* fi) {
    Q_UNUSED(mode);

    if (!s_instance) {
        return -ENOENT;
    }

    const QString pathStr = QString::fromUtf8(path).mid(1);
    StoreManager manager = s_instance->storeManager();
    if (manager.isBackupFile(pathStr)) {
        return -EACCES;
    }

    if (!manager.sourceExists(pathStr)) {
        const QString filesDir = QStringList({
            s_instance->storePath(), STORE_FILES_DIRNAME }).join("/");
        QDir dir;
        if (!dir.exists(filesDir)) {
            dir.mkpath(filesDir);
        }
        manager.createSource(pathStr);
    }

    const QString realPath = manager.getCurrentPath(pathStr);
    QFile file(realPath);
    if (!file.open(QIODevice::WriteOnly)) {
        return -EIO;
    }
    file.close();

    s_instance->refreshFileList();
    fi->flags |= O_WRONLY;
    return 0;
}

int ClericumFuse::fuseRename(const char* from, const char* to, unsigned int flags) {
    Q_UNUSED(flags);

    if (!s_instance) {
        return -ENOENT;
    }

    const QString fromPathStr = QString::fromUtf8(from).mid(1);
    const QString toPathStr = QString::fromUtf8(to).mid(1);

    if (fromPathStr == MOUNT_MARKER_FILE || toPathStr == MOUNT_MARKER_FILE) {
        return -EACCES;
    }

    if (s_instance->getFileList().value(fromPathStr).isEmpty()) {
        return -ENOENT;
    }

    const StoreManager manager = s_instance->storeManager();
    if (manager.isBackupFile(fromPathStr)) {
        QString fromSourceName;
        QString toSourceName;
        bool isBackupFrom = false;
        bool isBackupTo = false;

        if (!manager.parseVirtualName(fromPathStr, fromSourceName, isBackupFrom)) {
            return -ENOENT;
        }
        if (!manager.parseVirtualName(toPathStr, toSourceName, isBackupTo)) {
            return -EACCES;
        }

        const SourceInfo fromInfo = manager.getSource(fromSourceName);
        const SourceInfo toInfo = manager.getSource(toSourceName);
        if (fromInfo.name.isEmpty() || toInfo.name.isEmpty()) {
            return -ENOENT;
        }

        const QString fromBackupName = fromPathStr.left(fromPathStr.indexOf(separator));
        QFile backupFile(QStringList({ fromInfo.backupsPath, fromBackupName }).join("/"));

        if (fromSourceName == toSourceName) {
            const QString toBackupName = toPathStr.left(toPathStr.indexOf(separator));
            const QString toBackupPath = QStringList({ toInfo.backupsPath, toBackupName }).join("/");
            QFile::remove(toBackupPath);
            if (!backupFile.rename(toBackupPath)) {
                return -EIO;
            }
        } else {
            QFile::remove(toInfo.currentPath);
            if (!backupFile.rename(toInfo.currentPath)) {
                return -EIO;
            }
        }
    } else {
        const SourceInfo sourceInfo = manager.getSource(fromPathStr);
        if (sourceInfo.name.isEmpty()) {
            return -ENOENT;
        }

        QFile sourceFile(sourceInfo.currentPath);
        QString dummySourceName;
        bool dummyIsBackup = false;
        if (manager.parseVirtualName(toPathStr, dummySourceName, dummyIsBackup)
            && dummyIsBackup) {
            const SourceInfo toInfo = manager.getSource(dummySourceName);
            QFile::remove(toInfo.currentPath);
            if (!sourceFile.rename(toInfo.currentPath)) {
                return -EIO;
            }
        } else {
            const QString newCurrentPath = QStringList({
                s_instance->storePath(), STORE_FILES_DIRNAME, toPathStr }).join("/");
            if (!sourceFile.rename(newCurrentPath)) {
                return -EIO;
            }
        }
    }

    s_instance->refreshFileList();
    return 0;
}


