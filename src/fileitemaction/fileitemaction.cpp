#include <KAbstractFileItemActionPlugin>
#include <KFileItemListProperties>
#include <KLocalizedString>
#include <KPluginFactory>

#include <QAction>
#include <QByteArray>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QInputDialog>
#include <QVariantList>
#include <QWidget>

#include <optional>

import ClericumFuse;
import CommandHandler;
import StoreManager;

class ClericumFileItemAction : public KAbstractFileItemActionPlugin {
    Q_OBJECT

public:
    ClericumFileItemAction(QObject* parent, const QVariantList& args);
    ~ClericumFileItemAction() override;

    QList<QAction*> actions(const KFileItemListProperties& fileItemInfos,
        QWidget* parentWidget) override;

    static void logToDolphin(QtMsgType type, const QMessageLogContext& context,
        const QString& msg);

private:
    static ClericumFileItemAction* s_instance;
    QtMessageHandler originalHandler = nullptr;
};

K_PLUGIN_CLASS_WITH_JSON(ClericumFileItemAction, "fileitemaction.json")

ClericumFileItemAction* ClericumFileItemAction::s_instance = nullptr;

ClericumFileItemAction::ClericumFileItemAction(QObject* parent,
    const QVariantList& args)
    : KAbstractFileItemActionPlugin(parent) {
    s_instance = this;
    originalHandler = qInstallMessageHandler(ClericumFileItemAction::logToDolphin);
    Q_UNUSED(args);
}

ClericumFileItemAction::~ClericumFileItemAction() {
    s_instance = nullptr;
    qInstallMessageHandler(originalHandler);
}

void ClericumFileItemAction::logToDolphin(QtMsgType type,
    const QMessageLogContext& context, const QString& msg) {
    s_instance->originalHandler(type, context, msg);

    if (type == QtCriticalMsg) {
        s_instance->error(msg);
    }
}

QList<QAction*> ClericumFileItemAction::actions(
    const KFileItemListProperties& fileItemInfos, QWidget* parentWidget) {
    if (!fileItemInfos.isLocal()) {
        return {};
    }

    const QList<QUrl> urls = fileItemInfos.urlList();
    if (urls.size() != 1) {
        return {};
    }

    const QString path = urls[0].toLocalFile();
    if (path.isEmpty()) {
        return {};
    }

    const QFileInfo info(path);
    const bool isDir = info.isDir();
    const MountInfo mount = CommandHandler().findMountPoint(path);
    const bool isStore = isDir && QDir(path).exists(STORE_METADATA_FILENAME);
    const bool isMountPoint = isDir && readXattr(path, XATTR_STORE).has_value();

    QList<QAction*> actions;

    QAction* separatorAction = new QAction(parentWidget);
    separatorAction->setSeparator(true);
    actions.append(separatorAction);

    if (isDir && !isStore && !isMountPoint) {
        QAction* createStoreAction = new QAction(
            QIcon::fromTheme("folder-new"), i18n("Create store here"), parentWidget);
        connect(createStoreAction, &QAction::triggered, this, [this, path]() {
            (void)CommandHandler().executeCreate(path);
        });
        actions.append(createStoreAction);

        QAction* loadAction = new QAction(
            QIcon::fromTheme("media-mount"), i18n("Load store"), parentWidget);
        connect(loadAction, &QAction::triggered, this, [this, path, parentWidget]() {
            const QString storePath = QFileDialog::getExistingDirectory(
                parentWidget, i18n("Select store to mount into %1", path), path);
            if (storePath.isEmpty()) {
                return;
            }
            (void)CommandHandler().executeLoad(storePath, path);
        });
        actions.append(loadAction);
    } else if (isMountPoint) {
        QAction* unloadAction = new QAction(
            QIcon::fromTheme("media-eject"), i18n("Unload store"), parentWidget);
        connect(unloadAction, &QAction::triggered, this, [this, path]() {
            (void)CommandHandler().executeUnload(path);
        });
        actions.append(unloadAction);
    } else if (!mount.storePath.isEmpty() && !isDir) {
        const QString fileName = info.fileName();
        const QString virtualPath = QDir(mount.mountPath).filePath(fileName);

        StoreManager storeManager;
        storeManager.setStorePath(mount.storePath);
        const VirtualInfo info = storeManager.scanVirtuals().value(fileName);
        if (!info.name().isEmpty() && info.isBackup()) {
            QAction* loadBackupAction = new QAction(
                QIcon::fromTheme("document-open"), i18n("Load backup"), parentWidget);
            connect(loadBackupAction, &QAction::triggered, this, [this, virtualPath]() {
                (void)CommandHandler().executeBackupLoad(virtualPath);
            });
            actions.append(loadBackupAction);

            QAction* removeBackupAction = new QAction(
                QIcon::fromTheme("delete"), i18n("Remove backup"), parentWidget);
            connect(removeBackupAction, &QAction::triggered, this, [this, virtualPath]() {
                (void)CommandHandler().executeBackupRemove(virtualPath);
            });
            actions.append(removeBackupAction);
        } else {
            QAction* createBackupAction = new QAction(
                QIcon::fromTheme("backup"), i18n("Create backup"), parentWidget);
            connect(createBackupAction, &QAction::triggered, this,
                [this, virtualPath, parentWidget]() {
                    bool ok = false;
                    const QString name = QInputDialog::getText(parentWidget,
                        i18n("Create backup"), i18n("Backup name:"),
                        QLineEdit::Normal, QString(), &ok);
                    if (!ok || name.isEmpty()) {
                        return;
                    }
                    (void)CommandHandler().executeBackup(virtualPath, name);
                });
            actions.append(createBackupAction);
        }
    }

    return actions;
}

#include "fileitemaction.moc"
