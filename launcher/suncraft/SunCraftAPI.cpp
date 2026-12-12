// SPDX-License-Identifier: GPL-3.0-only
/*
 *  SunCraft - a Prism Launcher fork for sharing mod packs
 */

#include "SunCraftAPI.h"

#include <QHttpMultiPart>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <chrono>

#include "Application.h"
#include "BuildConfig.h"
#include "settings/SettingsObject.h"

namespace SunCraft {

QString serverUrl()
{
    QString url = APPLICATION->settings()->get("SunCraftServerOverride").toString().trimmed();
    if (url.isEmpty()) {
        url = BuildConfig.SUNCRAFT_URL;
    }
    while (url.endsWith('/')) {
        url.chop(1);
    }
    return url;
}

QString token()
{
    return APPLICATION->settings()->get("SunCraftToken").toString();
}

QString username()
{
    return APPLICATION->settings()->get("SunCraftUsername").toString();
}

bool isLoggedIn()
{
    return !token().isEmpty();
}

void setSession(const QString& newToken, const QString& name)
{
    APPLICATION->settings()->set("SunCraftToken", newToken);
    APPLICATION->settings()->set("SunCraftUsername", name);
}

void clearSession()
{
    setSession(QString(), QString());
}

QUrl url(const QString& path)
{
    return QUrl(serverUrl() + path);
}

static QNetworkRequest makeRequest(const QString& path)
{
    QNetworkRequest request(url(path));
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    request.setRawHeader("Accept", "application/json");
    const QString t = token();
    if (!t.isEmpty()) {
        request.setRawHeader("Authorization", QByteArray("Bearer ") + t.toUtf8());
    }
    request.setTransferTimeout(std::chrono::minutes(10));
    return request;
}

static void finish(QNetworkReply* reply, QObject* context, Callback callback)
{
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, callback] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);

        QString error;
        if (reply->error() != QNetworkReply::NoError || status >= 400) {
            error = doc.isObject() ? doc.object().value("error").toString() : QString();
            if (error.isEmpty()) {
                error = status > 0 ? QObject::tr("The SunCraft server answered %1.").arg(status)
                                   : QObject::tr("Couldn't reach the SunCraft server (%1).").arg(reply->errorString());
            }
            // A dead login token: forget it so the user is asked to log in again.
            if (status == 401 && isLoggedIn()) {
                clearSession();
            }
        } else if (!data.isEmpty() && parseError.error != QJsonParseError::NoError) {
            error = QObject::tr("The SunCraft server sent something unexpected.");
        }
        callback(doc, error, status);
    });
}

QNetworkReply* get(const QString& path, QObject* context, Callback callback)
{
    QNetworkReply* reply = APPLICATION->network()->get(makeRequest(path));
    finish(reply, context, std::move(callback));
    return reply;
}

QNetworkReply* sendJson(const QByteArray& verb, const QString& path, const QJsonObject& body, QObject* context, Callback callback)
{
    QNetworkRequest request = makeRequest(path);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply* reply = APPLICATION->network()->sendCustomRequest(request, verb, QJsonDocument(body).toJson(QJsonDocument::Compact));
    finish(reply, context, std::move(callback));
    return reply;
}

QNetworkReply* postMultipart(const QString& path, QHttpMultiPart* multiPart, QObject* context, Callback callback)
{
    QNetworkReply* reply = APPLICATION->network()->post(makeRequest(path), multiPart);
    multiPart->setParent(reply);  // freed together with the reply
    finish(reply, context, std::move(callback));
    return reply;
}

QUrl mrpackUrl(const QString& packId)
{
    QUrl result = url("/api/packs/" + QString::fromUtf8(QUrl::toPercentEncoding(packId)) + "/pack.mrpack");
    if (isLoggedIn()) {
        QUrlQuery query;
        query.addQueryItem("t", token());
        result.setQuery(query);
    }
    return result;
}

}  // namespace SunCraft
