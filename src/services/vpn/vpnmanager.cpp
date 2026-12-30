// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include <QHostAddress>
#include <QHostInfo>
#include <QPointer>
#include "services/integrations/geoip.h"
#include "services/platform/translator.h"
#include "services/vpn/vpnmanager.h"
#include "services/vpn/legacytunnels.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QSaveFile>
#include <QFileDevice>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QSettings>
#include <QDateTime>
#include <QTimer>
#include <QUuid>

VpnManager::VpnManager(WgTunnel *tunnel, QObject *parent)
    : QObject(parent), m_tunnel(tunnel ? tunnel : new StubWgTunnel(this))
{
    if (m_tunnel->parent() != this) m_tunnel->setParent(this);

    connect(m_tunnel, &WgTunnel::connected, this, [this](const QString &iface) {
        if (m_state != State::Connecting) {
            // Stale: the user cancelled mid-connect but the bring-up finished
            // anyway: tear it down or it lingers invisibly rerouting traffic.
            m_tunnel->down();
            return;
        }
        m_iface = iface;
        m_keepUp = true;
        m_retries = 0;
        stopRetry();
        setState(State::Connected);
        saveActiveTunnel(iface);
        emit interfaceUp(iface);
    });
    connect(m_tunnel, &WgTunnel::disconnected, this, [this]() {
        m_iface.clear();
        setState(State::Disconnected);
        clearActiveTunnel();
        const bool deliberate = m_userDown;
        m_userDown = false;
        emit interfaceDown(deliberate);
    });
    connect(m_tunnel, &WgTunnel::failed, this, [this](const QString &why) {
        m_error = why;
        m_iface.clear();
        if (m_keepUp && !m_tunnel->failureIsFinal()) scheduleRetry();
        setState(State::Failed);
        clearActiveTunnel();
        m_userDown = false;
        emit interfaceDown(false);
    });
    connect(m_tunnel, &WgTunnel::forwardedPort, this, [this](int port) {
        if (m_fwdPort == port) return;
        m_fwdPort = port;
        emit forwardedPortChanged();
    });

    m_retryTimer = new QTimer(this);
    m_retryTimer->setSingleShot(true);
    connect(m_retryTimer, &QTimer::timeout, this, [this]() {
        m_retryTick->stop();
        m_retryAt = 0;
        emit retryChanged();
        if (m_keepUp && (m_state == State::Failed || m_state == State::Disconnected) && indexOf(m_retryId) >= 0) {
            qInfo().noquote() << "[vpn] trying again, attempt" << m_retries;
            connectProfile(m_retryId);
        }
    });
    m_retryTick = new QTimer(this);
    m_retryTick->setInterval(1000);
    connect(m_retryTick, &QTimer::timeout, this, &VpnManager::retryChanged);

    load();
}

QString VpnManager::vpnDir() const
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                         + QStringLiteral("/vpn");
    QDir().mkpath(base);
    return base;
}

QString VpnManager::confPath(const QString &id) const
{
    return vpnDir() + QLatin1Char('/') + id + QStringLiteral(".conf");
}

int VpnManager::indexOf(const QString &id) const
{
    for (int i = 0; i < m_profiles.size(); ++i)
        if (m_profiles[i].id == id) return i;
    return -1;
}

void VpnManager::setState(State s)
{
    if (m_state == s) return;
    m_state = s;
    emit stateChanged();
}

bool VpnManager::tunnelIsReal() const { return m_tunnel && m_tunnel->isReal(); }

QString VpnManager::importConfig(const QString &name, const QString &confText)
{
    const bat::WgConfig cfg = bat::parseWireguardConfig(confText);
    m_importError.clear();
    if (!cfg.valid) { m_importError = tr_("vpn_err_conf").arg(cfg.error); return QString(); }

    const QString id = QUuid::createUuid().toString(QUuid::Id128);
    // The .conf holds a private key: write it owner-only, like wg-quick does.
    QSaveFile f(confPath(id));
    if (!f.open(QIODevice::WriteOnly)) { m_importError = tr_("vpn_err_save"); return QString(); }
    f.write(confText.toUtf8());
    if (!f.commit()) { m_importError = tr_("vpn_err_save"); return QString(); }
    QFile::setPermissions(confPath(id), QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    m_profiles.push_back(Profile{ id,
                                  name.trimmed().isEmpty() ? QStringLiteral("WireGuard") : name.trimmed(),
                                  cfg.peers.first().endpoint });
    saveIndex();
    emit profilesChanged();
    return id;
}

QString VpnManager::importFromFile(const QString &fileUrlOrPath, const QString &name)
{
    QString path = fileUrlOrPath;
    if (path.startsWith(QStringLiteral("file:")))
        path = QUrl(path).toLocalFile();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { m_importError = tr_("vpn_err_read").arg(path); return QString(); }
    const QString providedName = name.trimmed().isEmpty()
        ? QFileInfo(path).completeBaseName() : name;
    return importConfig(providedName, QString::fromUtf8(f.readAll()));
}

void VpnManager::renameProfile(const QString &id, const QString &name)
{
    const int i = indexOf(id);
    if (i < 0) return;
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return;
    if (m_profiles[i].name == trimmed) return;
    m_profiles[i].name = trimmed;
    saveIndex();
    emit profilesChanged();
}

void VpnManager::removeProfile(const QString &id)
{
    const int i = indexOf(id);
    if (i < 0) return;
    if (m_activeId == id) disconnectVpn();
    QFile::remove(confPath(id));
    m_profiles.remove(i);
    saveIndex();
    emit profilesChanged();
}

QVariantList VpnManager::profiles() const
{
    QVariantList out;
    for (const Profile &p : m_profiles) {
        if (p.cc.isEmpty() && !p.endpoint.isEmpty())
            const_cast<VpnManager *>(this)->resolveCountry(p.id);
        out.append(QVariantMap{ {QStringLiteral("id"), p.id},
                                {QStringLiteral("name"), p.name},
                                {QStringLiteral("endpoint"), p.endpoint},
                                {QStringLiteral("cc"), p.cc.toUpper()} });
    }
    return out;
}

// The endpoint is "host:port"; a hostname needs DNS before the geo lookup can
// say anything. Both steps are async and guarded by a QPointer, since a profile
// can be deleted while either is in flight.
void VpnManager::resolveCountry(const QString &id)
{
    const int i = indexOf(id);
    if (i < 0 || !m_profiles[i].cc.isEmpty()) return;

    const QString endpoint = m_profiles[i].endpoint;
    const int colon = endpoint.lastIndexOf(QLatin1Char(':'));
    QString host = colon > 0 ? endpoint.left(colon) : endpoint;
    host.remove(QLatin1Char('[')).remove(QLatin1Char(']'));   // IPv6 literal
    if (host.isEmpty()) return;

    if (!m_geoIp) {
        m_geoIp = new GeoIpResolver(this);
        connect(m_geoIp, &GeoIpResolver::resolved, this,
                [this](const QString &ip, const QString &cc) {
                    if (cc.isEmpty()) return;
                    bool touched = false;
                    for (Profile &p : m_profiles) {
                        if (p.cc.isEmpty() && p.pendingIp == ip) { p.cc = cc; touched = true; }
                    }
                    if (touched) emit profilesChanged();
                });
    }

    const QHostAddress addr(host);
    if (!addr.isNull()) {
        m_profiles[i].pendingIp = host;
        const QString cached = m_geoIp->cachedCountry(host);
        if (!cached.isEmpty()) { m_profiles[i].cc = cached; return; }
        m_geoIp->resolve(host);
        return;
    }

    QPointer<VpnManager> self(this);
    QHostInfo::lookupHost(host, this, [self, id](const QHostInfo &info) {
        if (!self || info.addresses().isEmpty()) return;
        const int j = self->indexOf(id);
        if (j < 0 || !self->m_profiles[j].cc.isEmpty()) return;
        const QString ip = info.addresses().first().toString();
        self->m_profiles[j].pendingIp = ip;
        const QString cached = self->m_geoIp->cachedCountry(ip);
        if (!cached.isEmpty()) { self->m_profiles[j].cc = cached; emit self->profilesChanged(); return; }
        self->m_geoIp->resolve(ip);
    });
}

QStringList VpnManager::legacyTunnels() const { return LegacyTunnels::find(); }

void VpnManager::removeLegacyTunnels()
{
    const QStringList names = LegacyTunnels::find();
    LegacyTunnels::remove(names, this, [this](bool ok) {
        qInfo() << "[vpn] old tunnel services removed:" << ok;
        emit legacyTunnelsRemoved(ok);
    });
}

int VpnManager::retryIn() const
{
    if (m_retryAt <= 0) return 0;
    const qint64 left = m_retryAt - QDateTime::currentMSecsSinceEpoch();
    return left > 0 ? int((left + 999) / 1000) : 0;
}

void VpnManager::scheduleRetry()
{
    static const int delays[] = {5, 10, 30, 60, 120};
    const int s = delays[qMin(m_retries, 4)];
    ++m_retries;
    m_retryAt = QDateTime::currentMSecsSinceEpoch() + qint64(s) * 1000;
    m_retryTimer->start(s * 1000);
    m_retryTick->start();
    qInfo().noquote() << "[vpn] dropped; trying again in" << s << "s";
    emit retryChanged();
}

void VpnManager::stopRetry()
{
    if (m_retryAt == 0 && !m_retryTimer->isActive()) return;
    m_retryTimer->stop();
    m_retryTick->stop();
    m_retryAt = 0;
    emit retryChanged();
}

void VpnManager::connectProfile(const QString &id)
{
    if (m_state == State::Connecting || m_state == State::Connected) return;
    stopRetry();
    m_retryId = id;
    if (indexOf(id) < 0) { m_error = tr_("vpn_err_gone"); setState(State::Failed); return; }

    QFile f(confPath(id));
    if (!f.open(QIODevice::ReadOnly)) { m_error = tr_("vpn_err_gone"); setState(State::Failed); return; }
    const QString confText = QString::fromUtf8(f.readAll());
    const bat::WgConfig cfg = bat::parseWireguardConfig(confText);
    if (!cfg.valid) { m_error = tr_("vpn_err_conf").arg(cfg.error); setState(State::Failed); return; }

    const QString tunnelConf = confPath(id);

    m_activeId = id;
    m_error.clear();
    m_lastTunnelConf = tunnelConf;
    QSettings().setValue(QStringLiteral("vpnLastProfileId"), id);
    setState(State::Connecting);
    m_tunnel->up(tunnelConf, cfg);
}

void VpnManager::connectLastUsed()
{
    const QString id = QSettings().value(QStringLiteral("vpnLastProfileId")).toString();
    if (id.isEmpty() || indexOf(id) < 0) return;
    // brought up by the app, not the person: keep it up from the start
    m_keepUp = true;
    connectProfile(id);
}

// The active-tunnel record (iface + conf + profile) is what makes a tunnel
// that outlived a previous app run adoptable. Real tunnels only: the stub
// dies with the process.
void VpnManager::saveActiveTunnel(const QString &iface) const
{
    if (!m_tunnel->isReal()) return;
    QSettings s;
    s.setValue(QStringLiteral("vpnActiveIface"), iface);
    s.setValue(QStringLiteral("vpnActiveConf"), m_lastTunnelConf);
    s.setValue(QStringLiteral("vpnActiveProfile"), m_activeId);
}

void VpnManager::clearActiveTunnel() const
{
    if (!m_tunnel->isReal()) return;
    QSettings s;
    s.remove(QStringLiteral("vpnActiveIface"));
    s.remove(QStringLiteral("vpnActiveConf"));
    s.remove(QStringLiteral("vpnActiveProfile"));
}

void VpnManager::adoptRunningTunnel()
{
    QSettings s;
    const QString iface = s.value(QStringLiteral("vpnActiveIface")).toString();
    if (iface.isEmpty()) return;
    const QString conf = s.value(QStringLiteral("vpnActiveConf")).toString();
    const QString profile = s.value(QStringLiteral("vpnActiveProfile")).toString();

    const bool stillUp = [&iface]() {
        // interfaceFromName misses Windows adapters (friendly vs internal name),
        // so scan both namings.
        for (const QNetworkInterface &ni : QNetworkInterface::allInterfaces())
            if ((ni.name() == iface || ni.humanReadableName() == iface)
                && (ni.flags() & QNetworkInterface::IsUp))
                return true;
        return false;
    }();

    if (!stillUp || conf.isEmpty() || !QFile::exists(conf)
        || !m_tunnel->adopt(conf, iface)) {
        clearActiveTunnel();
        return;
    }
    m_activeId = indexOf(profile) >= 0 ? profile : QString();
    m_lastTunnelConf = conf;
    m_iface = iface;
    setState(State::Connected);
    emit interfaceUp(iface);
}

void VpnManager::disconnectVpn()
{
    m_keepUp = false;
    m_retries = 0;
    stopRetry();
    if (m_state == State::Disconnected) return;
    m_activeId.clear();
    m_userDown = true;
    m_tunnel->down();          // disconnected() slot flips state + emits interfaceDown
    if (m_state == State::Failed) { m_iface.clear(); setState(State::Disconnected); emit interfaceDown(true); }
}

void VpnManager::saveIndex() const
{
    QJsonArray arr;
    for (const Profile &p : m_profiles)
        arr.append(QJsonObject{ {QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name} });
    QSaveFile f(vpnDir() + QStringLiteral("/profiles.json"));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    f.commit();
}

void VpnManager::load()
{
    QFile f(vpnDir() + QStringLiteral("/profiles.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isArray()) return;
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        const QString id = o.value(QStringLiteral("id")).toString();
        // drop index entries whose .conf vanished, so the list never lies
        if (id.isEmpty() || !QFile::exists(confPath(id))) continue;
        // endpoint comes from the .conf, not the index: it can't go stale
        QString endpoint;
        QFile cf(confPath(id));
        if (cf.open(QIODevice::ReadOnly)) {
            const bat::WgConfig cfg = bat::parseWireguardConfig(QString::fromUtf8(cf.readAll()));
            if (cfg.valid) endpoint = cfg.peers.first().endpoint;
        }
        m_profiles.push_back(Profile{ id, o.value(QStringLiteral("name")).toString(), endpoint });
    }
}
