// SPDX-License-Identifier: GPL-3.0-only
/*
 *  SunCraft - a Prism Launcher fork for sharing mod packs
 *  Small client for the SunCraft pack server (accounts + shared packs).
 */

#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>

class QHttpMultiPart;
class QNetworkReply;

namespace SunCraft {

/** Base URL of the pack server, without a trailing slash (settings override or build default). */
QString serverUrl();

/** Login token of the SunCraft account, or empty. */
QString token();
QString username();
bool isLoggedIn();
void setSession(const QString& token, const QString& username);
void clearSession();

/** Called with the parsed JSON on success, or with a human-readable error (and the HTTP status). */
using Callback = std::function<void(const QJsonDocument& doc, const QString& error, int status)>;

/** All requests carry the login token when there is one. `context` owns the callback's lifetime. */
QNetworkReply* get(const QString& path, QObject* context, Callback callback);
QNetworkReply* sendJson(const QByteArray& verb, const QString& path, const QJsonObject& body, QObject* context, Callback callback);
QNetworkReply* postMultipart(const QString& path, QHttpMultiPart* multiPart, QObject* context, Callback callback);

/** Download link of a pack's .mrpack (private packs get the login token appended). */
QUrl mrpackUrl(const QString& packId);

/** Plain URL helper, e.g. for pack icons. */
QUrl url(const QString& path);

}  // namespace SunCraft
