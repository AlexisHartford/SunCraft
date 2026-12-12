// SPDX-License-Identifier: GPL-3.0-only
/*
 *  SunCraft - "SunCraft" page of the New Instance dialog: browse shared packs and install them.
 */

#include "SunCraftPage.h"

#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QSplitter>
#include <QTextBrowser>
#include <QUrlQuery>
#include <QVBoxLayout>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceImportTask.h"
#include "SunCraftAPI.h"
#include "SunCraftAccountDialog.h"
#include "ui/dialogs/NewInstanceDialog.h"

SunCraftPage::SunCraftPage(NewInstanceDialog* dialog, QWidget* parent) : QWidget(parent), m_dialog(dialog)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    // search + share code
    auto* top = new QHBoxLayout();
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search shared packs…"));
    auto* searchButton = new QPushButton(tr("Search"), this);
    m_shareCode = new QLineEdit(this);
    m_shareCode->setPlaceholderText(tr("Share code"));
    m_shareCode->setMaximumWidth(120);
    auto* findButton = new QPushButton(tr("Find"), this);
    top->addWidget(m_search, 1);
    top->addWidget(searchButton);
    top->addSpacing(12);
    top->addWidget(m_shareCode);
    top->addWidget(findButton);
    layout->addLayout(top);

    // account row
    auto* accountRow = new QHBoxLayout();
    m_account = new QLabel(this);
    m_accountButton = new QPushButton(this);
    accountRow->addWidget(m_account, 1);
    accountRow->addWidget(m_accountButton);
    layout->addLayout(accountRow);

    // list + details
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    m_list = new QListWidget(splitter);
    m_list->setIconSize(QSize(40, 40));
    m_list->setSpacing(2);
    m_list->setWordWrap(true);
    m_details = new QTextBrowser(splitter);
    m_details->setOpenExternalLinks(true);
    splitter->addWidget(m_list);
    splitter->addWidget(m_details);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    layout->addWidget(splitter, 1);

    connect(searchButton, &QPushButton::clicked, this, &SunCraftPage::refresh);
    connect(m_search, &QLineEdit::returnPressed, this, &SunCraftPage::refresh);
    connect(findButton, &QPushButton::clicked, this, &SunCraftPage::findShareCode);
    connect(m_shareCode, &QLineEdit::returnPressed, this, &SunCraftPage::findShareCode);
    connect(m_list, &QListWidget::currentItemChanged, this, [this] { selectionChanged(); });
    connect(m_accountButton, &QPushButton::clicked, this, [this] {
        SunCraftAccountDialog accountDialog(this);
        accountDialog.exec();
        updateAccountLabel();
        refresh();
    });

    updateAccountLabel();
}

QIcon SunCraftPage::icon() const
{
    return APPLICATION->logo();
}

void SunCraftPage::openedImpl()
{
    updateAccountLabel();
    if (!m_loadedOnce) {
        m_loadedOnce = true;
        refresh();
    } else {
        suggestCurrent();
    }
}

void SunCraftPage::updateAccountLabel()
{
    if (SunCraft::isLoggedIn()) {
        m_account->setText(tr("Logged in to SunCraft as <b>%1</b> — your own packs are listed too.").arg(SunCraft::username().toHtmlEscaped()));
        m_accountButton->setText(tr("Account…"));
    } else {
        m_account->setText(tr("Public packs. Log in to also see your own packs, or type a friend's share code."));
        m_accountButton->setText(tr("Log in…"));
    }
}

void SunCraftPage::refresh()
{
    QString path = "/api/packs";
    const QString q = m_search->text().trimmed();
    if (!q.isEmpty()) {
        QUrlQuery query;
        query.addQueryItem("q", q);
        path += "?" + query.toString(QUrl::FullyEncoded);
    }
    m_details->setHtml(tr("<p>Loading packs…</p>"));
    SunCraft::get(path, this, [this](const QJsonDocument& doc, const QString& error, int) {
        m_list->clear();
        m_packs.clear();
        if (!error.isEmpty()) {
            m_details->setHtml(tr("<p><b>Couldn't load packs.</b></p><p>%1</p>").arg(error.toHtmlEscaped()));
            m_dialog->setSuggestedPack();
            return;
        }
        for (const auto& value : doc.array()) {
            addPack(value.toObject());
        }
        if (!m_pendingPackId.isEmpty()) {
            const QString pending = m_pendingPackId;
            m_pendingPackId.clear();
            selectPackById(pending);
            return;
        }
        if (m_list->count() == 0) {
            m_details->setHtml(tr("<p>No packs yet. Share one from any instance with <b>Share on SunCraft</b>.</p>"));
            m_dialog->setSuggestedPack();
        } else {
            m_list->setCurrentRow(0);
        }
    });
}

void SunCraftPage::selectPackById(const QString& packId)
{
    if (!m_loadedOnce) {
        m_pendingPackId = packId;  // refresh() picks it up when the page opens
        return;
    }
    SunCraft::get("/api/packs/" + QString::fromUtf8(QUrl::toPercentEncoding(packId)), this,
                  [this](const QJsonDocument& doc, const QString& error, int) {
                      if (!error.isEmpty()) {
                          m_details->setHtml(tr("<p><b>Couldn't open that pack.</b></p><p>%1</p>").arg(error.toHtmlEscaped()));
                          return;
                      }
                      addPack(doc.object(), true);
                  });
}

void SunCraftPage::findShareCode()
{
    const QString code = m_shareCode->text().trimmed();
    if (code.isEmpty()) {
        return;
    }
    SunCraft::get("/api/share/" + QString::fromUtf8(QUrl::toPercentEncoding(code)), this,
                  [this](const QJsonDocument& doc, const QString& error, int) {
                      if (!error.isEmpty()) {
                          m_details->setHtml(QString("<p><b>%1</b></p>").arg(error.toHtmlEscaped()));
                          return;
                      }
                      addPack(doc.object(), true);
                  });
}

void SunCraftPage::addPack(const QJsonObject& pack, bool select)
{
    const QString id = pack.value("id").toString();
    if (id.isEmpty()) {
        return;
    }
    // Already listed (e.g. found again by share code)? Just select it.
    if (m_packs.contains(id)) {
        for (int i = 0; i < m_list->count(); i++) {
            if (m_list->item(i)->data(Qt::UserRole).toString() == id) {
                if (select) {
                    m_list->setCurrentRow(i);
                }
                return;
            }
        }
    }
    m_packs.insert(id, pack);

    QString subtitle = tr("by %1 · v%2 · %3 files")
                           .arg(pack.value("ownerName").toString(tr("unknown")), pack.value("version").toString())
                           .arg(pack.value("modCount").toInt());
    const QString visibility = pack.value("visibility").toString();
    if (visibility == "Unlisted") {
        subtitle += tr(" · unlisted");
    } else if (visibility == "Private") {
        subtitle += tr(" · private");
    }
    auto* item = new QListWidgetItem(APPLICATION->logo(), pack.value("name").toString() + "\n" + subtitle, m_list);
    item->setData(Qt::UserRole, id);
    loadIcon(id, pack.value("iconUrl").toString());
    if (select) {
        m_list->setCurrentItem(item);
    }
}

void SunCraftPage::loadIcon(const QString& packId, const QString& iconUrl)
{
    if (iconUrl.isEmpty()) {
        return;
    }
    QNetworkRequest request{ QUrl(iconUrl) };
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    QNetworkReply* reply = APPLICATION->network()->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, packId] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            return;
        }
        const QString dir = FS::PathCombine(QDir::tempPath(), "suncraft-icons");
        QDir().mkpath(dir);
        const QString path = FS::PathCombine(dir, packId + ".png");
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            return;
        }
        file.write(reply->readAll());
        file.close();
        m_iconFiles.insert(packId, path);
        for (int i = 0; i < m_list->count(); i++) {
            if (m_list->item(i)->data(Qt::UserRole).toString() == packId) {
                m_list->item(i)->setIcon(QIcon(path));
            }
        }
        if (m_current.value("id").toString() == packId) {
            suggestCurrent();
        }
    });
}

void SunCraftPage::selectionChanged()
{
    auto* item = m_list->currentItem();
    if (item == nullptr) {
        m_current = {};
        m_dialog->setSuggestedPack();
        return;
    }
    const QString id = item->data(Qt::UserRole).toString();
    m_details->setHtml(tr("<p>Loading…</p>"));
    SunCraft::get("/api/packs/" + QString::fromUtf8(QUrl::toPercentEncoding(id)), this,
                  [this, id](const QJsonDocument& doc, const QString& error, int) {
                      auto* now = m_list->currentItem();
                      if (now == nullptr || now->data(Qt::UserRole).toString() != id) {
                          return;  // the user already picked another pack
                      }
                      if (!error.isEmpty()) {
                          m_details->setHtml(QString("<p><b>%1</b></p>").arg(error.toHtmlEscaped()));
                          m_current = {};
                          m_dialog->setSuggestedPack();
                          return;
                      }
                      showPack(doc.object());
                  });
}

void SunCraftPage::showPack(const QJsonObject& pack)
{
    m_current = pack;
    const auto mods = pack.value("mods").toArray();
    int optional = 0;
    int manual = 0;
    int clientOnly = 0;
    QStringList manualNames;
    for (const auto& value : mods) {
        const auto mod = value.toObject();
        if (mod.value("side").toString() == "Server") {
            continue;
        }
        if (mod.value("optional").toBool()) {
            optional++;
        }
        if (mod.value("side").toString() == "Client") {
            clientOnly++;
        }
        if (mod.value("downloadUrl").toString().isEmpty()) {
            manual++;
            manualNames << mod.value("name").toString().toHtmlEscaped();
        }
    }

    QString html;
    html += QString("<h2>%1</h2>").arg(pack.value("name").toString().toHtmlEscaped());
    html += tr("<p>by <b>%1</b> · version %2 · Minecraft %3 · %4 %5</p>")
                .arg(pack.value("ownerName").toString(tr("unknown")).toHtmlEscaped(), pack.value("version").toString().toHtmlEscaped(),
                     pack.value("minecraftVersion").toString().toHtmlEscaped(), pack.value("loader").toString().toHtmlEscaped(),
                     pack.value("loaderVersion").toString().toHtmlEscaped());
    const QString description = pack.value("description").toString();
    if (!description.isEmpty()) {
        html += "<p>" + description.toHtmlEscaped().replace("\n", "<br/>") + "</p>";
    }
    html += tr("<p>%1 files · %2 optional · %3 client-only</p>").arg(mods.size()).arg(optional).arg(clientOnly);
    if (manual > 0) {
        html += tr("<p><b>%1 file(s) must be downloaded by hand</b> (their authors block launchers): %2.<br/>"
                   "SunCraft will show you a link for each one and pick them up from your Downloads folder.</p>")
                    .arg(manual)
                    .arg(manualNames.join(", "));
    }
    const QString share = pack.value("shareCode").toString();
    if (!share.isEmpty()) {
        html += tr("<p>Share code: <b>%1</b> — give this to friends so they can find the pack.</p>").arg(share.toHtmlEscaped());
    }
    const int preparing = pack.value("preparingFiles").toInt();
    if (preparing > 0) {
        html += tr("<p><b>The server is still preparing this pack</b> (%1 files left). Try again in a minute.</p>").arg(preparing);
    }
    m_details->setHtml(html);
    suggestCurrent();
}

void SunCraftPage::suggestCurrent()
{
    if (!isOpened) {
        return;
    }
    const QString id = m_current.value("id").toString();
    if (id.isEmpty() || m_current.value("preparingFiles").toInt() > 0) {
        m_dialog->setSuggestedPack();
        return;
    }
    QMap<QString, QString> extraInfo;
    extraInfo.insert("pack_id", "suncraft:" + id);  // makes the instance a SunCraft-managed pack (updates)
    extraInfo.insert("pack_version_id", m_current.value("version").toString());

    m_dialog->setSuggestedPack(m_current.value("name").toString(), m_current.value("version").toString(),
                               new InstanceImportTask(SunCraft::mrpackUrl(id), true, this, std::move(extraInfo)));
    if (m_iconFiles.contains(id)) {
        m_dialog->setSuggestedIconFromFile(m_iconFiles.value(id), "suncraft_" + id);
    } else {
        m_dialog->setSuggestedIcon("default");
    }
}
