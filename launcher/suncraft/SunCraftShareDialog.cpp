// SPDX-License-Identifier: GPL-3.0-only
/*
 *  SunCraft - share an instance as a pack on the SunCraft server (or update the one you shared before).
 */

#include "SunCraftShareDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include "Application.h"
#include "FileSystem.h"
#include "SunCraftAPI.h"
#include "SunCraftAccountDialog.h"
#include "archive/ArchiveWriter.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "modplatform/ModIndex.h"
#include "modplatform/helpers/HashUtils.h"
#include "modplatform/packwiz/Packwiz.h"

namespace {

const QStringList kFolders = { "mods", "resourcepacks", "shaderpacks", "datapacks" };
const QStringList kConfigFolders = { "config", "defaultconfigs", "kubejs" };

QString folderForType(const QString& type)
{
    if (type == "ResourcePack") {
        return "resourcepacks";
    }
    if (type == "ShaderPack") {
        return "shaderpacks";
    }
    if (type == "DataPack") {
        return "datapacks";
    }
    return "mods";
}

bool hashFile(const QString& path, QString& sha1, QString& sha512, qint64& size)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QCryptographicHash h1(QCryptographicHash::Sha1);
    QCryptographicHash h512(QCryptographicHash::Sha512);
    size = 0;
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(1024 * 1024);
        h1.addData(chunk);
        h512.addData(chunk);
        size += chunk.size();
        QCoreApplication::processEvents();
    }
    sha1 = QString::fromLatin1(h1.result().toHex());
    sha512 = QString::fromLatin1(h512.result().toHex());
    return true;
}

}  // namespace

SunCraftShareDialog::SunCraftShareDialog(MinecraftInstance* instance, QWidget* parent) : QDialog(parent), m_instance(instance)
{
    setWindowTitle(tr("Share on SunCraft"));
    setWindowIcon(APPLICATION->logo());
    setMinimumWidth(480);

    auto* layout = new QVBoxLayout(this);
    m_header = new QLabel(this);
    m_header->setWordWrap(true);
    layout->addWidget(m_header);

    auto* form = new QFormLayout();
    m_name = new QLineEdit(instance->name(), this);
    m_description = new QPlainTextEdit(this);
    m_description->setPlaceholderText(tr("What is this pack about? (optional)"));
    m_description->setMaximumHeight(90);
    m_visibility = new QComboBox(this);
    m_visibility->addItem(tr("Public — anyone on the server can find it"), "Public");
    m_visibility->addItem(tr("Unlisted — only people with the share code"), "Unlisted");
    m_visibility->addItem(tr("Private — only you"), "Private");
    m_version = new QLineEdit(this);
    m_version->setPlaceholderText(tr("leave empty to count up automatically"));
    m_includeConfigs = new QCheckBox(tr("Include config files (config, defaultconfigs, kubejs)"), this);
    m_includeConfigs->setChecked(true);
    m_asNew = new QCheckBox(tr("Share as a new pack instead of updating the existing one"), this);
    m_asNew->setVisible(false);
    form->addRow(tr("Name:"), m_name);
    form->addRow(tr("Description:"), m_description);
    form->addRow(tr("Who can see it:"), m_visibility);
    form->addRow(tr("Version:"), m_version);
    form->addRow(QString(), m_includeConfigs);
    form->addRow(QString(), m_asNew);
    layout->addLayout(form);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_status);
    m_progress = new QProgressBar(this);
    m_progress->setVisible(false);
    layout->addWidget(m_progress);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_shareButton = buttons->addButton(tr("Share"), QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_shareButton, &QPushButton::clicked, this, &SunCraftShareDialog::startShare);
    layout->addWidget(buttons);

    m_header->setText(tr("Upload this instance's mod list so friends can install it with SunCraft. "
                         "Mods from CurseForge and Modrinth are linked, not uploaded; your own files are uploaded."));
    loadExisting();
}

void SunCraftShareDialog::loadExisting()
{
    if (m_instance->getManagedPackType() != "suncraft" || m_instance->getManagedPackID().isEmpty()) {
        return;
    }
    m_existingId = m_instance->getManagedPackID();
    SunCraft::get("/api/packs/" + QString::fromUtf8(QUrl::toPercentEncoding(m_existingId)), this,
                  [this](const QJsonDocument& doc, const QString& error, int) {
                      if (!error.isEmpty()) {
                          m_existingId.clear();
                          return;
                      }
                      const auto pack = doc.object();
                      m_ownsExisting = SunCraft::isLoggedIn() &&
                                       pack.value("ownerName").toString().compare(SunCraft::username(), Qt::CaseInsensitive) == 0;
                      if (!m_ownsExisting) {
                          m_header->setText(tr("This instance came from <b>%1</b>'s pack. Sharing it creates a new pack of your own.")
                                                .arg(pack.value("ownerName").toString().toHtmlEscaped()));
                          m_existingId.clear();
                          return;
                      }
                      m_header->setText(tr("This updates your pack <b>%1</b> (now version %2). Friends who installed it will be offered the update.")
                                            .arg(pack.value("name").toString().toHtmlEscaped(), pack.value("version").toString().toHtmlEscaped()));
                      m_name->setText(pack.value("name").toString());
                      m_description->setPlainText(pack.value("description").toString());
                      const int vis = m_visibility->findData(pack.value("visibility").toString());
                      if (vis >= 0) {
                          m_visibility->setCurrentIndex(vis);
                      }
                      m_asNew->setVisible(true);
                      for (const auto& value : pack.value("mods").toArray()) {
                          const auto mod = value.toObject();
                          if (mod.value("source").toString() == "Custom") {
                              m_serverCustom.insert(folderForType(mod.value("type").toString()) + "/" + mod.value("fileName").toString() + "|" +
                                                    mod.value("sha1").toString());
                          }
                      }
                  });
}

void SunCraftShareDialog::setBusy(bool busy, const QString& message)
{
    m_shareButton->setEnabled(!busy);
    m_name->setEnabled(!busy);
    m_status->setText(message);
    m_progress->setVisible(busy);
    if (busy) {
        m_progress->setRange(0, 0);
    }
}

QString SunCraftShareDialog::loaderUid(QString* loaderName) const
{
    const struct {
        const char* uid;
        const char* name;
    } loaders[] = { { "net.neoforged", "neoforge" },
                    { "net.minecraftforge", "forge" },
                    { "net.fabricmc.fabric-loader", "fabric" },
                    { "org.quiltmc.quilt-loader", "quilt" } };
    auto* profile = m_instance->getPackProfile();
    for (const auto& loader : loaders) {
        const QString version = profile->getComponentVersion(loader.uid);
        if (!version.isEmpty()) {
            *loaderName = loader.name;
            return version;
        }
    }
    return {};
}

bool SunCraftShareDialog::scanFiles()
{
    const QString root = m_instance->gameRoot();
    for (const auto& folder : kFolders) {
        const QDir dir(FS::PathCombine(root, folder));
        if (!dir.exists()) {
            continue;
        }

        // Prism keeps where each file came from in <folder>/.index/*.pw.toml
        QHash<QString, Packwiz::V1::Mod> metadata;
        const QDir indexDir(FS::PathCombine(dir.absolutePath(), ".index"));
        if (indexDir.exists()) {
            for (const auto& tomlName : indexDir.entryList({ "*.pw.toml" }, QDir::Files)) {
                auto meta = Packwiz::V1::getIndexForMod(indexDir, tomlName);
                if (meta.isValid() && !meta.filename.isEmpty()) {
                    metadata.insert(meta.filename, meta);
                }
            }
        }

        for (const auto& info : dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
            const QString fileName = info.fileName();
            if (fileName.endsWith(".disabled") || fileName.startsWith('.')) {
                m_scan.skippedDisabled++;
                continue;
            }
            if (fileName.contains('"') || fileName.contains('/') || fileName.contains('\\')) {
                continue;
            }
            m_status->setText(tr("Checking %1…").arg(fileName));

            QString sha1;
            QString sha512;
            qint64 size = 0;
            if (!hashFile(info.absoluteFilePath(), sha1, sha512, size)) {
                continue;
            }
            const QString path = folder + "/" + fileName;
            QJsonObject entry;
            entry["path"] = path;
            entry["sha1"] = sha1;
            entry["sha512"] = sha512;
            entry["size"] = size;

            bool linked = false;
            if (metadata.contains(fileName)) {
                const auto& meta = metadata[fileName];
                // If the file was swapped by hand, the metadata no longer describes it.
                const bool hashMatches = (meta.hashFormat == "sha1" && meta.hash.compare(sha1, Qt::CaseInsensitive) == 0) ||
                                         (meta.hashFormat == "sha512" && meta.hash.compare(sha512, Qt::CaseInsensitive) == 0) ||
                                         (meta.hashFormat != "sha1" && meta.hashFormat != "sha512");
                if (hashMatches) {
                    const bool curseforge = meta.provider == ModPlatform::ResourceProvider::FLAME;
                    entry["provider"] = curseforge ? "curseforge" : "modrinth";
                    entry["projectId"] = meta.projectId.toString();
                    entry["fileId"] = meta.fileId.toString();
                    entry["url"] = meta.url.toString();
                    entry["name"] = meta.name;
                    const QString side = meta.side.toString();
                    entry["side"] = side.isEmpty() ? "both" : side;
                    QString slug = meta.slug;  // can come back as the index file name ("create.pw.toml")
                    if (slug.endsWith(".pw.toml", Qt::CaseInsensitive))
                        slug.chop(8);
                    if (folder == "mods" && !slug.isEmpty()) {
                        entry["pageUrl"] = curseforge ? "https://www.curseforge.com/minecraft/mc-mods/" + slug
                                                      : "https://modrinth.com/mod/" + slug;
                    }
                    if (curseforge && meta.url.isEmpty()) {
                        m_scan.blocked++;
                    }
                    linked = true;
                    m_scan.fromPlatforms++;
                }
            }
            if (!linked) {
                entry["name"] = info.completeBaseName();
                entry["side"] = "both";
                // Ask the server to look it up on CurseForge/Modrinth before deciding to upload it.
                m_scan.unlinkedMurmur2.insert(m_scan.files.size(), Hashing::hash(info.absoluteFilePath(), Hashing::Algorithm::Murmur2));
            }
            m_scan.files.append(entry);
        }
    }
    return !m_scan.files.isEmpty();
}

QString SunCraftShareDialog::buildOverridesZip()
{
    const QString root = m_instance->gameRoot();
    QStringList files;
    for (const auto& folder : kConfigFolders) {
        const QString dir = FS::PathCombine(root, folder);
        if (!QDir(dir).exists()) {
            continue;
        }
        QDirIterator it(dir, QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            files << it.next();
        }
    }
    if (files.isEmpty()) {
        return {};
    }
    const QString zipPath = FS::PathCombine(QDir::tempPath(), QString("suncraft-configs-%1.zip").arg(QCoreApplication::applicationPid()));
    QFile::remove(zipPath);
    MMCZip::ArchiveWriter zip(zipPath);
    if (!zip.open()) {
        return {};
    }
    const QDir rootDir(root);
    for (const auto& file : files) {
        if (!zip.addFile(file, rootDir.relativeFilePath(file))) {
            qWarning() << "Could not add" << file << "to the config zip";
        }
    }
    if (!zip.close()) {
        return {};
    }
    return zipPath;
}

QString SunCraftShareDialog::summary() const
{
    QString text = tr("%1 files: %2 linked from CurseForge/Modrinth, %3 of your own to upload (%4 MB).")
                       .arg(m_scan.files.size())
                       .arg(m_scan.fromPlatforms)
                       .arg(m_scan.uploadPaths.size())
                       .arg(m_scan.uploadBytes / (1024.0 * 1024.0), 0, 'f', 1);
    if (m_scan.blocked > 0) {
        text += tr(" %1 of them block launchers, so friends will be asked to download those by hand.").arg(m_scan.blocked);
    }
    return text;
}

void SunCraftShareDialog::fail(const QString& message)
{
    if (!m_overridesZip.isEmpty()) {
        QFile::remove(m_overridesZip);
        m_overridesZip.clear();
    }
    setBusy(false, tr("Sharing failed: %1").arg(message));
}

void SunCraftShareDialog::startShare()
{
    if (!SunCraftAccountDialog::ensureLoggedIn(this)) {
        return;
    }
    if (m_name->text().trimmed().isEmpty()) {
        m_status->setText(tr("Give the pack a name."));
        return;
    }

    setBusy(true, tr("Looking at the instance's files…"));
    m_scan = Scan();
    if (!scanFiles()) {
        setBusy(false, tr("This instance has no mods, resource packs or shaders to share."));
        return;
    }
    m_overridesZip = m_includeConfigs->isChecked() ? buildOverridesZip() : QString();
    identifyUnlinked();
}

// Step 1: files without Prism metadata (e.g. a pack imported from a CurseForge zip) are looked up by hash,
// so they get linked instead of uploaded.
void SunCraftShareDialog::identifyUnlinked()
{
    if (m_scan.unlinkedMurmur2.isEmpty()) {
        ensurePack();
        return;
    }
    QJsonArray items;
    for (auto it = m_scan.unlinkedMurmur2.constBegin(); it != m_scan.unlinkedMurmur2.constEnd(); ++it) {
        const auto entry = m_scan.files.at(it.key()).toObject();
        QJsonObject item;
        item["path"] = entry.value("path").toString();
        item["sha1"] = entry.value("sha1").toString();
        item["murmur2"] = it.value();
        items.append(item);
    }
    m_status->setText(tr("Looking up %1 files on CurseForge and Modrinth…").arg(items.size()));

    QJsonObject wrapper;  // sendJson takes an object; the server reads the "items" array
    wrapper["items"] = items;
    SunCraft::sendJson("POST", "/api/manage/identify", wrapper, this, [this](const QJsonDocument& doc, const QString& error, int) {
        QHash<QString, QJsonObject> found;
        if (error.isEmpty()) {
            for (const auto& value : doc.array()) {
                const auto obj = value.toObject();
                found.insert(obj.value("path").toString(), obj);
            }
        }
        for (auto it = m_scan.unlinkedMurmur2.constBegin(); it != m_scan.unlinkedMurmur2.constEnd(); ++it) {
            auto entry = m_scan.files.at(it.key()).toObject();
            const QString path = entry.value("path").toString();
            if (found.contains(path)) {
                const auto match = found.value(path);
                entry["provider"] = match.value("provider").toString();
                entry["projectId"] = match.value("projectId").toString();
                entry["fileId"] = match.value("fileId").toString();
                entry["url"] = match.value("url").toString();
                entry["pageUrl"] = match.value("pageUrl").toString();
                if (!match.value("name").toString().isEmpty()) {
                    entry["name"] = match.value("name").toString();
                }
                if (!match.value("side").toString().isEmpty()) {
                    entry["side"] = match.value("side").toString();
                }
                m_scan.fromPlatforms++;
                if (match.value("provider").toString() == "curseforge" && match.value("url").toString().isEmpty()) {
                    m_scan.blocked++;
                }
                m_scan.files.replace(it.key(), entry);
            } else if (!m_serverCustom.contains(path + "|" + entry.value("sha1").toString())) {
                m_scan.uploadPaths << path;
                m_scan.uploadBytes += static_cast<qint64>(entry.value("size").toDouble());
            }
        }
        m_scan.unlinkedMurmur2.clear();
        m_status->setText(summary());
        ensurePack();
    });
}

// Step 2: update the pack you shared before, or create a new one.
void SunCraftShareDialog::ensurePack()
{
    // A pack was already created by an earlier try in this window that failed later on: reuse it.
    if (!m_packId.isEmpty()) {
        uploadNextFile(0);
        return;
    }
    if (!m_existingId.isEmpty() && m_ownsExisting && !m_asNew->isChecked()) {
        m_packId = m_existingId;
        uploadNextFile(0);
        return;
    }
    QString loader;
    const QString loaderVersion = loaderUid(&loader);
    QJsonObject body;
    body["name"] = m_name->text().trimmed();
    body["description"] = m_description->toPlainText().trimmed();
    body["visibility"] = m_visibility->currentData().toString();
    body["minecraftVersion"] = m_instance->getPackProfile()->getComponentVersion("net.minecraft");
    body["loader"] = loader.isEmpty() ? "neoforge" : loader;
    body["loaderVersion"] = loaderVersion;
    body["recommendedRamMb"] = m_instance->settings()->get("MaxMemAlloc").toInt();

    SunCraft::sendJson("POST", "/api/manage/packs", body, this, [this](const QJsonDocument& doc, const QString& error, int) {
        if (!error.isEmpty()) {
            fail(error);
            return;
        }
        m_packId = doc.object().value("id").toString();
        uploadNextFile(0);
    });
}

// Step 3: your own files, one request each (keeps every upload under proxy limits like Cloudflare's 100 MB).
void SunCraftShareDialog::uploadNextFile(int index)
{
    if (index >= m_scan.uploadPaths.size()) {
        uploadOverrides();
        return;
    }
    const QString path = m_scan.uploadPaths.at(index);
    const QString absolute = FS::PathCombine(m_instance->gameRoot(), path);
    auto* file = new QFile(absolute);
    if (!file->open(QIODevice::ReadOnly)) {
        delete file;
        fail(tr("Couldn't read %1").arg(path));
        return;
    }
    m_status->setText(summary() + "\n" + tr("Uploading %1 (%2 of %3)…").arg(QFileInfo(absolute).fileName()).arg(index + 1).arg(m_scan.uploadPaths.size()));

    auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    file->setParent(multi);
    QHttpPart pathPart;
    pathPart.setHeader(QNetworkRequest::ContentDispositionHeader, "form-data; name=\"path\"");
    pathPart.setBody(path.toUtf8());
    multi->append(pathPart);
    QHttpPart filePart;
    filePart.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QString("form-data; name=\"file\"; filename=\"%1\"").arg(QFileInfo(absolute).fileName()));
    filePart.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
    filePart.setBodyDevice(file);
    multi->append(filePart);

    QNetworkReply* reply = SunCraft::postMultipart(
        "/api/manage/packs/" + QString::fromUtf8(QUrl::toPercentEncoding(m_packId)) + "/custom-file", multi, this,
        [this, index, path](const QJsonDocument&, const QString& error, int status) {
            if (!error.isEmpty()) {
                fail(status == 413 ? tr("%1 is too big to upload through the server's proxy (max 100 MB per file).").arg(path) : error);
                return;
            }
            uploadNextFile(index + 1);
        });
    connect(reply, &QNetworkReply::uploadProgress, this, [this](qint64 sent, qint64 total) {
        if (total > 0) {
            m_progress->setRange(0, 1000);
            m_progress->setValue(static_cast<int>(sent * 1000 / total));
        }
    });
}

// Step 4: the config folders as one zip (also its own request).
void SunCraftShareDialog::uploadOverrides()
{
    if (m_overridesZip.isEmpty()) {
        publish();
        return;
    }
    auto* file = new QFile(m_overridesZip);
    if (!file->open(QIODevice::ReadOnly)) {
        delete file;
        publish();
        return;
    }
    m_status->setText(summary() + "\n" + tr("Uploading config files…"));
    auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    file->setParent(multi);
    QHttpPart part;
    part.setHeader(QNetworkRequest::ContentDispositionHeader, "form-data; name=\"file\"; filename=\"overrides.zip\"");
    part.setHeader(QNetworkRequest::ContentTypeHeader, "application/zip");
    part.setBodyDevice(file);
    multi->append(part);
    SunCraft::postMultipart("/api/manage/packs/" + QString::fromUtf8(QUrl::toPercentEncoding(m_packId)) + "/overrides", multi, this,
                            [this](const QJsonDocument&, const QString& error, int status) {
                                QFile::remove(m_overridesZip);
                                m_overridesZip.clear();
                                if (!error.isEmpty()) {
                                    fail(status == 413 ? tr("The config files are over 100 MB. Untick \"Include config files\" and try again.") : error);
                                    return;
                                }
                                publish();
                            });
}

// Step 5: the file list itself (small: everything was linked or uploaded already).
void SunCraftShareDialog::publish()
{
    QString loader;
    const QString loaderVersion = loaderUid(&loader);

    QJsonObject manifest;
    manifest["name"] = m_name->text().trimmed();
    manifest["description"] = m_description->toPlainText().trimmed();
    manifest["visibility"] = m_visibility->currentData().toString();
    manifest["minecraftVersion"] = m_instance->getPackProfile()->getComponentVersion("net.minecraft");
    if (!loader.isEmpty()) {
        manifest["loader"] = loader;
        manifest["loaderVersion"] = loaderVersion;
    }
    if (!m_version->text().trimmed().isEmpty()) {
        manifest["version"] = m_version->text().trimmed();
    }
    manifest["files"] = m_scan.files;

    auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart manifestPart;
    manifestPart.setHeader(QNetworkRequest::ContentDispositionHeader, "form-data; name=\"manifest\"");
    manifestPart.setBody(QJsonDocument(manifest).toJson(QJsonDocument::Compact));
    multi->append(manifestPart);

    m_status->setText(summary() + "\n" + tr("Publishing…"));
    m_progress->setRange(0, 0);
    SunCraft::postMultipart(
        "/api/manage/packs/" + QString::fromUtf8(QUrl::toPercentEncoding(m_packId)) + "/publish", multi, this,
        [this](const QJsonDocument& doc, const QString& error, int) {
            if (!error.isEmpty()) {
                fail(error);
                return;
            }
            const auto pack = doc.object();
            const QString id = pack.value("id").toString();
            const QString version = pack.value("version").toString();
            // Remember the link, so the next Share updates this pack and the Modpack page offers updates.
            m_instance->setManagedPack("suncraft", id, pack.value("name").toString(), version, version);
            setBusy(false, QString());

            QString message = tr("<p><b>%1</b> is shared as version %2.</p>")
                                  .arg(pack.value("name").toString().toHtmlEscaped(), version.toHtmlEscaped());
            message += tr("<p>Share code: <b style='font-size:16px'>%1</b><br/>Friends open <i>Add Instance → SunCraft</i> and type it in, "
                          "or find it on %2.</p>")
                           .arg(pack.value("shareCode").toString().toHtmlEscaped(), SunCraft::serverUrl().toHtmlEscaped());
            if (pack.value("preparingFiles").toInt() > 0) {
                message += tr("<p>The server needs a minute to finish preparing %1 file(s) before it can be installed.</p>")
                               .arg(pack.value("preparingFiles").toInt());
            }
            QMessageBox::information(this, tr("Shared!"), message);
            accept();
        });
}
