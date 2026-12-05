// SPDX-License-Identifier: GPL-3.0-only
// Protocol endpoints and client identity adapted from chiaki-ng's PSNAccountID
// and holepunch.c at 0e16950165f06e5c3291537c2eeba6e852be7120.
// The combined Chiaki build is AGPL-3.0 with its OpenSSL exception; see notices.
#include "veyra/ui/PsnService.h"
#include "veyra/remoteplay/ChiakiBackend.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QUrlQuery>
#include <windows.h>
#include <wincrypt.h>
#include <algorithm>
#include <cstring>

namespace veyra::ui {
namespace {
constexpr auto tokenUrl="https://auth.api.sonyentertainmentnetwork.com/2.0/oauth/token";
constexpr auto redirectUrl="https://remoteplay.dl.playstation.net/remoteplay/redirect";
constexpr auto clientId="ba495a24-818c-472b-b12d-ff231c1b5745";
// Public Remote Play client identity from upstream, not a user credential.
constexpr auto clientSecret="mvaiZkRsAsI1IBkY";
constexpr auto scope="psn:clientapp referenceDataService:countryConfig.read pushNotification:webSocket.desktop.connect sessionManager:remotePlaySession.system.update";
constexpr qsizetype responseLimit=256*1024;
QString pathString(const std::filesystem::path& p) { return QString::fromStdWString(p.wstring()); }
void wipe(QByteArray& b) { b.fill('\0'); b.clear(); }
QString randomHex(int bytes) {
    QByteArray value(bytes, '\0');
    for(int i=0;i<bytes;++i)value[i]=char(QRandomGenerator::system()->generate()&255u);
    return QString::fromLatin1(value.toHex());
}
QByteArray basicAuth() { return "Basic "+(QByteArray(clientId)+':'+clientSecret).toBase64(); }
QString primaryPs4() { return QString(64, QLatin1Char('0')); }
QVariantMap primaryPs4Entry() {
    return {{"id",primaryPs4()},{"label",PsnService::tr("Primary PS4 (Remote Play must be enabled on the console)")},{"ps5",false}};
}
struct ProtectedBlob {
    DATA_BLOB value{};
    ~ProtectedBlob() { if(value.pbData) { SecureZeroMemory(value.pbData,value.cbData); LocalFree(value.pbData); } }
};
}
PsnService::Account::~Account() { clear(); }
void PsnService::Account::clear() { wipe(access); wipe(refresh); id.clear(); expiry=0; }
PsnService::PsnService(std::filesystem::path storageDir,QObject* parent,QNetworkAccessManager* network)
    : QObject(parent), network_(network?network:new QNetworkAccessManager(this)),directory_(std::move(storageDir)) {
    loadAccount();
    if(signedIn()) {
        consoles_.append(primaryPs4Entry());
        status_=tr("PSN sign-in loaded. Click Refresh Consoles to fetch PS5, or select your primary PS4.");
    }
}
PsnService::~PsnService() { abortRequest(); }
bool PsnService::signedIn() const { return !account_.id.isEmpty() && validToken(account_.refresh); }
bool PsnService::validToken(const QByteArray& value) {
    return !value.isEmpty()&&value.size()<=8192&&std::all_of(value.begin(),value.end(),[](char c){return c>=33&&c<=126;});
}
bool PsnService::validDuid(const QString& value) {
    return value.size()==64&&std::all_of(value.begin(),value.end(),[](QChar c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');});
}
QUrl PsnService::authorizationUrl() {
    loginState_=randomHex(32);
    loginStarted_=QDateTime::currentSecsSinceEpoch();
    QUrl url(QStringLiteral("https://auth.api.sonyentertainmentnetwork.com/2.0/oauth/authorize"));
    QUrlQuery q;
    q.addQueryItem("service_entity","urn:service-entity:psn");
    q.addQueryItem("response_type","code");q.addQueryItem("client_id",clientId);
    q.addQueryItem("redirect_uri",redirectUrl);q.addQueryItem("scope",scope);
    q.addQueryItem("request_locale","en_US");q.addQueryItem("ui","pr");
    q.addQueryItem("service_logo","ps");q.addQueryItem("layout_type","popup");
    q.addQueryItem("smcid","remoteplay");q.addQueryItem("prompt","always");
    q.addQueryItem("PlatformPrivacyWs1","minimal");
    q.addQueryItem("duid","0000000700410080"+randomHex(16));
    q.addQueryItem("state",loginState_);url.setQuery(q);return url;
}
void PsnService::beginLogin() {
    if(busy_)return;
    const auto url=authorizationUrl();
    if(!QDesktopServices::openUrl(url)) {loginState_.clear();fail(tr("Unable to open the system browser. Please check your default browser settings."));return;}
    status_=tr("After signing in on Sony's page, copy the full callback URL from the address bar below. Your password is only entered in the browser.");emit changed();
}
void PsnService::completeLogin(const QString& callbackUrl) {
    if(busy_)return;
    if(loginState_.isEmpty()||QDateTime::currentSecsSinceEpoch()-loginStarted_>600) {
        loginState_.clear();fail(tr("Sign-in session expired. Please click Sign in to PSN again."));return;
    }
    const auto text=callbackUrl.trimmed();
    const QUrl url(text,QUrl::StrictMode);const QUrlQuery q(url);
    const auto items=q.queryItems(QUrl::FullyDecoded);
    const auto count=[&](const QString& key){return std::count_if(items.begin(),items.end(),[&](const auto& x){return x.first==key;});};
    const auto code=q.queryItemValue("code",QUrl::FullyDecoded).toUtf8();
    if(text.size()>16384||!url.isValid()||url.scheme()!="https"||url.host()!="remoteplay.dl.playstation.net"
       ||url.path()!="/remoteplay/redirect"||url.port(-1)!=-1||!url.userInfo().isEmpty()||url.hasFragment()
       ||count("state")!=1||q.queryItemValue("state",QUrl::FullyDecoded)!=loginState_
       ||count("code")!=1||q.hasQueryItem("error")||!validToken(code)) {
        fail(tr("The callback URL is invalid or does not belong to this sign-in session. Please copy the full URL from the current sign-in page."));return;
    }
    loginState_.clear();pending_.clear();tokenRequest(code,false);
}
void PsnService::abortRequest() {
    if(reply_) {
        auto* r=reply_.data();reply_.clear();r->disconnect(this);r->abort();r->deleteLater();
    }
    busy_=false;
}
void PsnService::cancel() {
    abortRequest();pending_.clear();loginState_.clear();refreshing_=false;
    status_=tr("PSN operation canceled.");emit changed();
}
void PsnService::fail(const QString& message) {
    busy_=false;refreshing_=false;pending_.clear();status_=message;emit changed();
}
void PsnService::requestJson(const QUrl& url,const QByteArray& authorization,const QByteArray& body,bool post,JsonHandler handler) {
    QNetworkRequest req(url);
    req.setTransferTimeout(20000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setRawHeader("Authorization",authorization);req.setRawHeader("Accept","application/json");
    req.setRawHeader("Accept-Language","en-US");
    if(post)req.setHeader(QNetworkRequest::ContentTypeHeader,"application/x-www-form-urlencoded");
    busy_=true;
    QNetworkReply* reply=post?network_->post(req,body):network_->get(req);reply_=reply;
    reply->setReadBufferSize(responseLimit+1);
    auto payload=std::make_shared<QByteArray>();
    auto oversized=std::make_shared<bool>(false);
    connect(reply,&QNetworkReply::readyRead,this,[this,reply,payload,oversized]{
        if(reply_!=reply)return;
        payload->append(reply->readAll());
        if(payload->size()>responseLimit){*oversized=true;reply->abort();}
    });
    // Absolute deadline also bounds slow servers that keep sending tiny chunks.
    QTimer::singleShot(25000,reply,[reply]{if(!reply->isFinished())reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,payload,oversized,bearer=authorization.startsWith("Bearer "),handler=std::move(handler)] {
        if(reply_!=reply)return;
        reply_.clear();payload->append(reply->readAll());
        const int http=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool ok=reply->error()==QNetworkReply::NoError&&http>=200&&http<300;
        reply->deleteLater();
        if(*oversized||payload->size()>responseLimit) {wipe(*payload);fail(tr("PSN response exceeded the size limit."));return;}
        if(!ok) {
            wipe(*payload);
            if(bearer&&http==401) {
                account_.expiry=1; (void)saveAccount();
                fail(tr("PSN access token has expired. Click Refresh Consoles or Connect to refresh sign-in."));return;
            }
            if(refreshing_&&(http==400||http==401||http==403)){account_.clear();accountId_.clear();consoles_.clear();}
            fail(http==400||http==401||http==403?tr("PSN authorization expired or was denied. Please sign in again.")
                :tr("PSN request failed (HTTP %1). Please check your network and try again.").arg(http));return;
        }
        QJsonParseError error;const auto doc=QJsonDocument::fromJson(*payload,&error);wipe(*payload);
        if(error.error!=QJsonParseError::NoError||!doc.isObject()){fail(tr("PSN returned invalid data."));return;}
        handler(doc.object());
    });
    emit changed();
}
void PsnService::tokenRequest(const QByteArray& code,bool refresh) {
    refreshing_=refresh;pending_.clear();
    if(refresh){pending_.id=account_.id;pending_.refresh=account_.refresh;}
    QUrlQuery q;q.addQueryItem("grant_type",refresh?"refresh_token":"authorization_code");
    q.addQueryItem(refresh?"refresh_token":"code",QString::fromUtf8(code));
    q.addQueryItem("scope",scope);q.addQueryItem("redirect_uri",redirectUrl);
    status_=refresh?tr("Refreshing PSN sign-in…"):tr("Completing PSN sign-in…");
    QByteArray form;
    for(const auto& item:q.queryItems()) {
        if(!form.isEmpty())form+='&';
        form+=QUrl::toPercentEncoding(item.first)+'='+QUrl::toPercentEncoding(item.second);
    }
    requestJson(QUrl(tokenUrl),basicAuth(),form,true,[this,refresh](const QJsonObject& o){
        const auto access=o.value("access_token").toString().toUtf8();
        auto refreshToken=o.value("refresh_token").toString().toUtf8();
        if(refresh&&refreshToken.isEmpty())refreshToken=account_.refresh;
        const double seconds=o.value("expires_in").toDouble(0);
        if(!validToken(access)||!validToken(refreshToken)||seconds<1||seconds>366.0*86400.0){fail(tr("PSN sign-in response is missing a valid token or expiration time."));return;}
        pending_.access=access;pending_.refresh=refreshToken;
        pending_.expiry=QDateTime::currentSecsSinceEpoch()+qint64(seconds);
        if(refresh)acceptAccount();else accountRequest();
    });
}
void PsnService::accountRequest() {
    // Sony's token introspection API uses a path segment. Never log this URL,
    // follow redirects, or send it to a host obtained from an API response.
    const auto encoded=QUrl::toPercentEncoding(QString::fromUtf8(pending_.access));
    requestJson(QUrl::fromEncoded(QByteArray(tokenUrl)+'/'+encoded),basicAuth(),{},false,[this](const QJsonObject& o){
        const auto id=remoteplay::accountIdFromDecimal(o.value("user_id").toString().toStdString());
        if(!id){fail(tr("Unable to retrieve PSN Account ID. Please sign in again."));return;}
        pending_.id=QString::fromStdString(remoteplay::accountIdToBase64(*id));acceptAccount();
    });
}
void PsnService::acceptAccount() {
    const bool accountSwitch=account_.id!=pending_.id;
    const bool hadSavedAccount=QFile::exists(pathString(directory_/L"psn-account.dat"));
    Account previous;
    previous.access.swap(account_.access);previous.refresh.swap(account_.refresh);
    previous.id=account_.id;previous.expiry=account_.expiry;
    account_.access.swap(pending_.access);account_.refresh.swap(pending_.refresh);
    account_.id=pending_.id;account_.expiry=pending_.expiry;pending_.clear();
    accountId_=account_.id;refreshing_=false;saveFailed_=!saveAccount();
    if(saveFailed_&&accountSwitch&&hadSavedAccount) {
        // Never accept B in memory while an older A is the account loaded next
        // launch (in particular both accounts' primary PS4 use the same ID).
        account_.clear();account_.access.swap(previous.access);account_.refresh.swap(previous.refresh);
        account_.id=previous.id;account_.expiry=previous.expiry;accountId_=account_.id;
        fail(tr("Failed to save encrypted credentials for the new account; account was not switched. Check folder permissions and sign in again."));return;
    }
    consoles_.clear();consoles_.append(primaryPs4Entry());discovered_.clear();fetchConsoles();
}
QVariantList PsnService::parseConsoles(const QJsonObject& o) {
    QVariantList result;QSet<QString> seen;
    for(const auto& entry:o.value("clients").toArray()) {
        const auto client=entry.toObject(),device=client.value("device").toObject();
        const QString id=client.value("duid").toString().toLower();
        if(!validDuid(id)||id==primaryPs4()||seen.contains(id))continue;
        bool enabled=false;for(const auto& feature:device.value("enabledFeatures").toArray())if(feature.toString()=="remotePlay")enabled=true;
        if(!enabled)continue;
        auto name=device.value("name").toString().trimmed();if(name.isEmpty())name=QStringLiteral("PS5");
        name.remove(QChar('\n'));name.remove(QChar('\r'));
        result.append(QVariantMap{{"id",id},{"label",name.left(128)+QStringLiteral(" · PS5")},{"ps5",true}});seen.insert(id);
    }
    return result;
}
void PsnService::fetchConsoles(int offset) {
    status_=tr("Fetching PSN consoles…");
    QUrl url(QStringLiteral("https://web.np.playstation.com/api/cloudAssistedNavigation/v2/users/me/clients"));
    QUrlQuery q;q.addQueryItem("platform","PS5");q.addQueryItem("includeFields","device");q.addQueryItem("limit","10");q.addQueryItem("offset",QString::number(offset));url.setQuery(q);
    requestJson(url,"Bearer "+account_.access,{},false,[this,offset](const QJsonObject& o){
        if(!o.value("clients").isArray()){fail(tr("Invalid PSN console list format. Try refreshing again or select your primary PS4."));return;}
        auto page=parseConsoles(o);
        for(const auto& c:page){bool duplicate=false;for(const auto& old:discovered_)if(old.toMap().value("id")==c.toMap().value("id"))duplicate=true;if(!duplicate)discovered_.append(c);}
        if(o.value("clients").toArray().size()==10&&offset<90){fetchConsoles(offset+10);return;}
        consoles_=discovered_;consoles_.append(primaryPs4Entry());discovered_.clear();busy_=false;
        status_=saveFailed_?tr("Signed in, but failed to write the encrypted credential file; usable for this session, and you will need to sign in again after restarting.")
            :tr("Select a PS5 or your account's primary PS4. First-time connection works via PSN without prior LAN pairing. Remote Play must be enabled on the console.");
        emit changed();
    });
}
void PsnService::refreshConsoles() {
    if(busy_)return;
    if(!signedIn()){fail(tr("Please sign in to PSN first."));return;}
    if(!validToken(account_.access)||account_.expiry<=QDateTime::currentSecsSinceEpoch()+120){tokenRequest(account_.refresh,true);return;}
    discovered_.clear();fetchConsoles();
}
bool PsnService::prepareConnection(const QString& duid,remoteplay::NativeConnectRequest& request) {
    if(busy_){status_=tr("Please wait for the PSN operation to finish before connecting.");emit changed();return false;}
    if(!signedIn()){fail(tr("Please sign in to PSN first."));return false;}
    if(!validToken(account_.access)||account_.expiry<=QDateTime::currentSecsSinceEpoch()+120){tokenRequest(account_.refresh,true);return false;}
    const auto chosen=std::find_if(consoles_.begin(),consoles_.end(),[&](const QVariant& v){return v.toMap().value("id").toString()==duid;});
    if(chosen==consoles_.end()||!validDuid(duid)){fail(tr("Please select a console from the list or refresh the console list."));return false;}
    const auto id=remoteplay::accountIdFromBase64(account_.id.toStdString());if(!id){fail(tr("Invalid PSN Account ID. Please sign in again."));return false;}
    request.psn=true;request.ps5=chosen->toMap().value("ps5").toBool();request.psnDuid=duid.toStdString();
    request.psnToken.assign(std::string_view(account_.access.constData(),size_t(account_.access.size())));
    request.credentials.accountId=*id;request.host.clear();
    if(!request.ps5)request.video.codec=remoteplay::Codec::H264;
    status_=tr("Connecting via PSN…");emit changed();return true;
}
bool PsnService::saveAccount() {
    QJsonObject o{{"version",1},{"access",QString::fromUtf8(account_.access)},{"refresh",QString::fromUtf8(account_.refresh)},
                  {"account",account_.id},{"expiry",QString::number(account_.expiry)}};
    auto bytes=QJsonDocument(o).toJson(QJsonDocument::Compact);ProtectedBlob encrypted;
    DATA_BLOB input{DWORD(bytes.size()),reinterpret_cast<BYTE*>(bytes.data())};
    const bool protectedOk=CryptProtectData(&input,L"Veyra PSN login",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&encrypted.value)!=FALSE;
    wipe(bytes);if(!protectedOk)return false;
    if(!QDir().mkpath(pathString(directory_)))return false;
    QSaveFile file(pathString(directory_/L"psn-account.dat"));file.setDirectWriteFallback(false);
    if(!file.open(QIODevice::WriteOnly))return false;
    if(file.write(reinterpret_cast<const char*>(encrypted.value.pbData),encrypted.value.cbData)!=encrypted.value.cbData)return false;
    return file.commit();
}
void PsnService::loadAccount() {
    QFile file(pathString(directory_/L"psn-account.dat"));if(!file.exists())return;
    if(!file.open(QIODevice::ReadOnly)||file.size()<=0||file.size()>65536){status_=tr("Unable to read the encrypted PSN credential file. Please sign in again.");return;}
    auto encrypted=file.readAll();DATA_BLOB input{DWORD(encrypted.size()),reinterpret_cast<BYTE*>(encrypted.data())};ProtectedBlob plain;
    if(!CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain.value)){status_=tr("Unable to decrypt the PSN credential file; use the original Windows account or sign in again.");return;}
    auto bytes=QByteArray(reinterpret_cast<const char*>(plain.value.pbData),plain.value.cbData);
    const auto o=QJsonDocument::fromJson(bytes).object();wipe(bytes);
    auto access=o.value("access").toString().toUtf8(),refresh=o.value("refresh").toString().toUtf8();
    const auto id=o.value("account").toString();bool expiryOk=false;const auto expiry=o.value("expiry").toString().toLongLong(&expiryOk);
    if(o.value("version").toInt()!=1||!validToken(access)||!validToken(refresh)||!remoteplay::accountIdFromBase64(id.toStdString())||!expiryOk||expiry<=0){wipe(access);wipe(refresh);status_=tr("Saved PSN session format is invalid. Please sign in again.");return;}
    account_.access.swap(access);account_.refresh.swap(refresh);account_.id=id;account_.expiry=expiry;accountId_=id;
}
void PsnService::signOut() {
    cancel();const auto path=pathString(directory_/L"psn-account.dat");
    if(QFile::exists(path)&&!QFile::remove(path)){fail(tr("Unable to delete the encrypted PSN credential file. Please check folder permissions."));return;}
    account_.clear();accountId_.clear();consoles_.clear();discovered_.clear();
    status_=tr("Signed out of PSN on this PC; LAN pairings and active streams are unaffected.");emit changed();
}
}
