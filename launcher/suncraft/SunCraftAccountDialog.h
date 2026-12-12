// SPDX-License-Identifier: GPL-3.0-only
/*
 *  SunCraft - log in to / sign up for a SunCraft pack-server account.
 */

#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

class SunCraftAccountDialog : public QDialog {
    Q_OBJECT

   public:
    explicit SunCraftAccountDialog(QWidget* parent = nullptr);

    /** Shows the dialog if not logged in yet. Returns true when logged in afterwards. */
    static bool ensureLoggedIn(QWidget* parent);

   private:
    void showState();
    void submit(bool createAccount);
    void setBusy(bool busy, const QString& message = QString());

    QStackedWidget* m_pages = nullptr;
    QLabel* m_loggedInLabel = nullptr;
    QLineEdit* m_username = nullptr;
    QLineEdit* m_password = nullptr;
    QLineEdit* m_invite = nullptr;
    QLabel* m_inviteLabel = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_loginButton = nullptr;
    QPushButton* m_registerButton = nullptr;
};
