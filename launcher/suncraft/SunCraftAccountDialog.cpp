// SPDX-License-Identifier: GPL-3.0-only
/*
 *  SunCraft - log in to / sign up for a SunCraft pack-server account.
 */

#include "SunCraftAccountDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "Application.h"
#include "SunCraftAPI.h"

SunCraftAccountDialog::SunCraftAccountDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("SunCraft account"));
    setWindowIcon(APPLICATION->logo());
    setMinimumWidth(380);

    auto* layout = new QVBoxLayout(this);
    m_pages = new QStackedWidget(this);
    layout->addWidget(m_pages);

    // --- page 0: logged in
    auto* loggedIn = new QWidget(m_pages);
    auto* loggedInLayout = new QVBoxLayout(loggedIn);
    m_loggedInLabel = new QLabel(loggedIn);
    m_loggedInLabel->setWordWrap(true);
    loggedInLayout->addWidget(m_loggedInLabel);
    auto* logoutButton = new QPushButton(tr("Log out"), loggedIn);
    loggedInLayout->addWidget(logoutButton, 0, Qt::AlignLeft);
    loggedInLayout->addStretch();
    m_pages->addWidget(loggedIn);
    connect(logoutButton, &QPushButton::clicked, this, [this] {
        SunCraft::sendJson("POST", "/api/auth/logout", {}, this, [](const QJsonDocument&, const QString&, int) {});
        SunCraft::clearSession();
        showState();
    });

    // --- page 1: log in / sign up
    auto* form = new QWidget(m_pages);
    auto* formLayout = new QVBoxLayout(form);
    auto* intro = new QLabel(tr("A SunCraft account lets you share your packs and see the packs friends share with you.\n"
                                "This is separate from your Minecraft (Microsoft) account."),
                             form);
    intro->setWordWrap(true);
    formLayout->addWidget(intro);

    auto* fields = new QFormLayout();
    m_username = new QLineEdit(form);
    m_username->setPlaceholderText(tr("3–24 letters, numbers, _ . -"));
    m_password = new QLineEdit(form);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(tr("at least 8 characters"));
    m_invite = new QLineEdit(form);
    m_invite->setPlaceholderText(tr("only needed to create an account"));
    m_inviteLabel = new QLabel(tr("Invite code:"), form);
    fields->addRow(tr("Username:"), m_username);
    fields->addRow(tr("Password:"), m_password);
    fields->addRow(m_inviteLabel, m_invite);
    m_inviteLabel->setVisible(false);
    m_invite->setVisible(false);
    formLayout->addLayout(fields);

    auto* buttons = new QHBoxLayout();
    m_loginButton = new QPushButton(tr("Log in"), form);
    m_loginButton->setDefault(true);
    m_registerButton = new QPushButton(tr("Create account"), form);
    buttons->addWidget(m_loginButton);
    buttons->addWidget(m_registerButton);
    buttons->addStretch();
    formLayout->addLayout(buttons);
    m_pages->addWidget(form);

    connect(m_loginButton, &QPushButton::clicked, this, [this] { submit(false); });
    connect(m_registerButton, &QPushButton::clicked, this, [this] { submit(true); });
    connect(m_password, &QLineEdit::returnPressed, this, [this] { submit(false); });

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    auto* close = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(close);

    // Does this server want an invite code for sign-ups?
    SunCraft::get("/api/auth/options", this, [this](const QJsonDocument& doc, const QString& error, int) {
        if (!error.isEmpty()) {
            return;
        }
        const auto obj = doc.object();
        const bool invite = obj.value("inviteRequired").toBool();
        m_inviteLabel->setVisible(invite);
        m_invite->setVisible(invite);
        m_registerButton->setVisible(obj.value("allowRegistration").toBool(true));
    });

    showState();
}

void SunCraftAccountDialog::showState()
{
    if (SunCraft::isLoggedIn()) {
        m_loggedInLabel->setText(tr("You're logged in to SunCraft as <b>%1</b>.<br/>Server: %2")
                                     .arg(SunCraft::username().toHtmlEscaped(), SunCraft::serverUrl().toHtmlEscaped()));
        m_pages->setCurrentIndex(0);
    } else {
        m_pages->setCurrentIndex(1);
        m_username->setFocus();
    }
    m_status->clear();
}

void SunCraftAccountDialog::setBusy(bool busy, const QString& message)
{
    m_loginButton->setEnabled(!busy);
    m_registerButton->setEnabled(!busy);
    m_status->setText(message);
}

void SunCraftAccountDialog::submit(bool createAccount)
{
    QJsonObject body;
    body["username"] = m_username->text().trimmed();
    body["password"] = m_password->text();
    if (createAccount && m_invite->isVisible()) {
        body["inviteCode"] = m_invite->text().trimmed();
    }
    setBusy(true, createAccount ? tr("Creating your account…") : tr("Logging in…"));
    SunCraft::sendJson("POST", createAccount ? "/api/auth/register" : "/api/auth/login", body, this,
                       [this](const QJsonDocument& doc, const QString& error, int) {
                           setBusy(false);
                           if (!error.isEmpty()) {
                               m_status->setText(QString("<span style='color:#f2555a'>%1</span>").arg(error.toHtmlEscaped()));
                               return;
                           }
                           const auto obj = doc.object();
                           SunCraft::setSession(obj.value("token").toString(), obj.value("user").toObject().value("username").toString());
                           m_password->clear();
                           accept();
                       });
}

bool SunCraftAccountDialog::ensureLoggedIn(QWidget* parent)
{
    if (SunCraft::isLoggedIn()) {
        return true;
    }
    SunCraftAccountDialog dialog(parent);
    dialog.exec();
    return SunCraft::isLoggedIn();
}
