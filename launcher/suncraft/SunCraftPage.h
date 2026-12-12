// SPDX-License-Identifier: GPL-3.0-only
/*
 *  SunCraft - "SunCraft" page of the New Instance dialog: browse shared packs and install them.
 */

#pragma once

#include <QHash>
#include <QJsonObject>
#include <QWidget>

#include "ui/pages/BasePage.h"

class NewInstanceDialog;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QTextBrowser;

class SunCraftPage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit SunCraftPage(NewInstanceDialog* dialog, QWidget* parent = nullptr);
    ~SunCraftPage() override = default;

    QString displayName() const override { return tr("SunCraft"); }
    QIcon icon() const override;
    QString id() const override { return "suncraft"; }
    QString helpPage() const override { return QString(); }
    bool shouldDisplay() const override { return true; }
    void openedImpl() override;
    void retranslate() override {}

    /** Selects a pack by its server id (used by suncraft://pack/<id> links). */
    void selectPackById(const QString& packId);

   private:
    void refresh();
    void findShareCode();
    void addPack(const QJsonObject& pack, bool select = false);
    void selectionChanged();
    void showPack(const QJsonObject& pack);
    void suggestCurrent();
    void updateAccountLabel();
    void loadIcon(const QString& packId, const QString& iconUrl);

    NewInstanceDialog* m_dialog = nullptr;
    QLineEdit* m_search = nullptr;
    QLineEdit* m_shareCode = nullptr;
    QLabel* m_account = nullptr;
    QPushButton* m_accountButton = nullptr;
    QListWidget* m_list = nullptr;
    QTextBrowser* m_details = nullptr;

    QHash<QString, QJsonObject> m_packs;  // id -> summary
    QHash<QString, QString> m_iconFiles;  // id -> local icon file
    QJsonObject m_current;                // full pack of the selected item
    bool m_loadedOnce = false;
    QString m_pendingPackId;              // from a link, selected once the list has loaded
};
