// SPDX-License-Identifier: GPL-3.0-only
/*
 *  SunCraft - share an instance as a pack on the SunCraft server (or update the one you shared before).
 */

#pragma once

#include <QDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>

class MinecraftInstance;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;

class SunCraftShareDialog : public QDialog {
    Q_OBJECT

   public:
    SunCraftShareDialog(MinecraftInstance* instance, QWidget* parent = nullptr);

   private:
    struct Scan {
        QJsonArray files;        // PublishFile entries
        QStringList uploadPaths;  // relative paths that must be uploaded (your own files)
        qint64 uploadBytes = 0;
        int fromPlatforms = 0;
        int blocked = 0;
        int skippedDisabled = 0;
    };

    void loadExisting();
    void startShare();
    bool scanFiles(Scan& scan);
    QString buildOverridesZip();
    void createPackThenPublish(const Scan& scan, const QString& overridesZip);
    void publish(const QString& packId, const Scan& scan, const QString& overridesZip);
    void setBusy(bool busy, const QString& message);
    QString loaderUid(QString* loaderName) const;

    MinecraftInstance* m_instance = nullptr;
    QString m_existingId;            // pack this instance came from / was shared as
    bool m_ownsExisting = false;
    QSet<QString> m_serverCustom;     // "path|sha1" of your files the server already has

    QLabel* m_header = nullptr;
    QLineEdit* m_name = nullptr;
    QPlainTextEdit* m_description = nullptr;
    QComboBox* m_visibility = nullptr;
    QLineEdit* m_version = nullptr;
    QCheckBox* m_includeConfigs = nullptr;
    QCheckBox* m_asNew = nullptr;
    QLabel* m_status = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_shareButton = nullptr;
};
