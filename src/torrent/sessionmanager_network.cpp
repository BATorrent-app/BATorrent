// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// SessionManager: network/privacy slice. VPN interface binding + kill switch,
// proxy (SOCKS5/HTTP, leak-proof mode) and the peer-blocklist IP filter. Split
// out of sessionmanager.cpp verbatim; no behaviour change.

#include "torrent/sessionmanager.h"
#include "torrent/ipblocklist.h"

#include <libtorrent/settings_pack.hpp>
#include <libtorrent/version.hpp>
#include <libtorrent/ip_filter.hpp>
#include <libtorrent/torrent_flags.hpp>
#include <QSettings>
#include <QNetworkInterface>
#include <QAbstractSocket>
#include <QFile>
#include <QString>
#include <QDebug>

// The port told to trackers and the DHT instead of the listen port (the VPN's
// forwarded one). announce_port came in libtorrent 2.0.11; the app ships the
// fork, which has it, but the CI test builds use the distro's older one.
static void setAnnouncePort(lt::settings_pack &pack, int port)
{
#if LIBTORRENT_VERSION_NUM >= 20011
    pack.set_int(lt::settings_pack::announce_port, port);
#else
    Q_UNUSED(pack); Q_UNUSED(port);
#endif
}

// --- VPN / Interface binding ---

void SessionManager::setOutgoingInterface(const QString &interfaceName)
{
    qDebug() << "[session] setOutgoingInterface:" << interfaceName;
    m_outgoingInterface = interfaceName;
    QSettings("BATorrent", "BATorrent").setValue("outgoingInterface", interfaceName);
    m_killSwitchActive = false;
    // Resume torrents that the killswitch paused: otherwise switching VPNs
    // or going back to "any interface" leaves them paused forever.
    for (auto &h : m_killSwitchPaused) {
        if (h.is_valid()) h.resume();
    }
    m_killSwitchPaused.clear();
    applyDirectRoute();   // the direct session binds to it even while the VPN is up

    // The VPN's proxy is reached on 127.0.0.1, which a socket bound to an
    // adapter cannot do: the choice is kept and applied once it is lifted.
    if (m_vpnProxyPort > 0) return;

    lt::settings_pack pack;

    if (interfaceName.isEmpty()) {
        // Any interface
        pack.set_str(lt::settings_pack::outgoing_interfaces, "");
        int port = listenPort();
        QString listenIface = QString("0.0.0.0:%1").arg(port > 0 ? port : 6881);
        pack.set_str(lt::settings_pack::listen_interfaces, listenIface.toStdString());
    } else {
        pack.set_str(lt::settings_pack::outgoing_interfaces, interfaceName.toStdString());

        // Resolve the interface IP for listen_interfaces. interfaceFromName matches
        // the adapter's internal name; a WireGuard tunnel is reported by its
        // friendly/service name (its .conf basename), which only matches
        // humanReadableName: so fall back to a scan or the bind silently no-ops.
        QNetworkInterface ni = QNetworkInterface::interfaceFromName(interfaceName);
        if (!ni.isValid()) {
            for (const QNetworkInterface &cand : QNetworkInterface::allInterfaces()) {
                if (cand.humanReadableName() == interfaceName) { ni = cand; break; }
            }
        }
        QString listenAddr = "0.0.0.0";
        for (const auto &entry : ni.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol) {
                listenAddr = entry.ip().toString();
                break;
            }
        }
        int port = listenPort();
        QString listenIface = QString("%1:%2").arg(listenAddr).arg(port > 0 ? port : 6881);
        pack.set_str(lt::settings_pack::listen_interfaces, listenIface.toStdString());
    }

    applySettings(pack);
}

QString SessionManager::outgoingInterface() const
{
    return m_outgoingInterface;
}

void SessionManager::setKillSwitchEnabled(bool enabled)
{
    m_killSwitchEnabled = enabled;
    QSettings("BATorrent", "BATorrent").setValue("killSwitchEnabled", enabled);
    if (!enabled) {
        m_killSwitchActive = false;
        for (auto &h : m_killSwitchPaused) {
            if (h.is_valid()) h.resume();
        }
        m_killSwitchPaused.clear();
    }
}

bool SessionManager::killSwitchEnabled() const
{
    return m_killSwitchEnabled;
}

void SessionManager::setAutoResumeOnReconnect(bool enabled)
{
    m_autoResume = enabled;
    QSettings("BATorrent", "BATorrent").setValue("autoResumeOnReconnect", enabled);
}

bool SessionManager::autoResumeOnReconnect() const
{
    return m_autoResume;
}

void SessionManager::checkInterfaceStatus()
{
    if (m_outgoingInterface.isEmpty() || !m_killSwitchEnabled || m_vpnProxyPort > 0)
        return;

    QNetworkInterface ni = QNetworkInterface::interfaceFromName(m_outgoingInterface);
    bool isUp = ni.isValid()
                && (ni.flags() & QNetworkInterface::IsUp)
                && (ni.flags() & QNetworkInterface::IsRunning);

    // Check if interface has an IPv4 address
    bool hasIp = false;
    if (isUp) {
        for (const auto &entry : ni.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol) {
                hasIp = true;
                break;
            }
        }
    }

    bool interfaceOk = isUp && hasIp;

    if (!interfaceOk && !m_killSwitchActive) {
        // Interface just went down: pause all running torrents
        qDebug() << "[session] KILL SWITCH TRIGGERED — interface" << m_outgoingInterface << "is down";
        m_killSwitchActive = true;
        m_killSwitchPaused.clear();
        for (auto &h : m_torrents) {
            if (!h.is_valid()) continue;
            lt::torrent_status st = h.status();
            if (!(st.flags & lt::torrent_flags::paused)) {
                h.pause();
                m_killSwitchPaused.insert(h);
            }
        }
        emit killSwitchTriggered();
    } else if (interfaceOk && m_killSwitchActive) {
        // Interface came back: re-apply binding and optionally resume
        m_killSwitchActive = false;
        setOutgoingInterface(m_outgoingInterface);

        if (m_autoResume) {
            for (auto &h : m_killSwitchPaused) {
                if (h.is_valid())
                    h.resume();
            }
        }
        m_killSwitchPaused.clear();
        qDebug() << "[session] VPN interface restored:" << m_outgoingInterface;
        emit interfaceRestored();
    }
}

// --- Proxy ---

void SessionManager::setProxySettings(int type, const QString &host, int port,
                                       const QString &user, const QString &pass)
{
    m_proxy.set(type, host, port, user, pass);
    applyProxy();
}

void SessionManager::setProxyLeakProof(bool enabled)
{
    m_proxy.setLeakProof(enabled);
    // Re-apply the active proxy so the change takes effect immediately.
    applyProxy();
}

void SessionManager::applyProxy()
{
    applyDirectRoute();   // torrents around the VPN: the network as with it off
    if (m_vpnProxyPort <= 0) {
        lt::settings_pack pack = m_proxy.settings(m_anonymousMode);
        setAnnouncePort(pack, 0);
        m_session.apply_settings(pack);
        return;
    }
    // leak-proof always: UPnP, NAT-PMP and LSD would announce the real
    // address around the tunnel
    lt::settings_pack pack = bat::buildProxySettings(1, QStringLiteral("127.0.0.1"), m_vpnProxyPort,
                                                     m_vpnProxyUser, m_vpnProxyPass, true, m_anonymousMode);
    pack.set_str(lt::settings_pack::outgoing_interfaces, "");
    setAnnouncePort(pack, m_vpnAnnouncePort);
    m_session.apply_settings(pack);   // the VPN's session only
}

void SessionManager::setVpnAnnouncePort(int port)
{
    port = qBound(0, port, 65535);
    if (port == m_vpnAnnouncePort) return;
    m_vpnAnnouncePort = port;
    if (m_vpnProxyPort <= 1) return;   // applied with the proxy when it comes
    qInfo() << "[session] vpn forwarded port" << port;
    lt::settings_pack pack;
    setAnnouncePort(pack, port);
    m_session.apply_settings(pack);
    // tell the trackers and the DHT now, not at the next interval
    for (auto &h : m_torrents) {
        if (!h.is_valid() || m_directHandles.count(h)) continue;
        h.force_reannounce(0, -1, lt::torrent_handle::ignore_min_interval);
        h.force_dht_announce();
    }
}

void SessionManager::setVpnProxy(int port, const QString &user, const QString &pass)
{
    const bool was = m_vpnProxyPort > 0;
    const int before = m_vpnProxyPort;
    m_vpnProxyPort = qMax(0, port);
    if (m_vpnProxyPort <= 1) m_vpnAnnouncePort = 0;   // the tunnel that forwarded it is gone
    m_vpnProxyUser = user;
    m_vpnProxyPass = pass;
    qInfo().noquote() << "[session] vpn proxy" << (m_vpnProxyPort > 1 ? QStringLiteral("on port %1").arg(m_vpnProxyPort)
                                                   : m_vpnProxyPort == 1 ? QStringLiteral("holding traffic")
                                                                         : QStringLiteral("off"));
    applyProxy();
    // A new proxy only applies to new connections: peers already connected
    // around it (while the VPN was off, or before it came up) would carry on
    // over the real address. Pausing the session drops every connection and
    // resuming it reconnects through the proxy; each torrent keeps its own
    // paused or running state.
    if (m_vpnProxyPort > 0 && m_vpnProxyPort != before) {
        m_session.pause();
        m_session.resume();
    }
    // lifted: the interface the user chose (if any) applies again
    if (was && m_vpnProxyPort == 0) setOutgoingInterface(m_outgoingInterface);
}

bool SessionManager::proxyLeakProof() const { return m_proxy.leakProof(); }

int SessionManager::proxyType() const { return m_proxy.type(); }
QString SessionManager::proxyHost() const { return m_proxy.host(); }
int SessionManager::proxyPort() const { return m_proxy.port(); }
QString SessionManager::proxyUser() const { return m_proxy.user(); }
QString SessionManager::proxyPass() const { return m_proxy.pass(); }

// --- IP Filter ---

void SessionManager::loadIpFilter(const QString &filePath)
{
    m_ipFilterPath = filePath;
    rebuildIpFilter();
}

void SessionManager::loadAutoBlocklist(const QString &filePath)
{
    m_autoBlocklistPath = filePath;
    rebuildIpFilter();
}

// Merge whichever lists are set (manual file + auto-updated bad-peer list) into a
// single ip_filter: libtorrent has one filter slot, so both sources accumulate.
void SessionManager::rebuildIpFilter()
{
    lt::ip_filter filter;
    int count = 0;
    for (const QString &path : {m_ipFilterPath, m_autoBlocklistPath}) {
        if (path.isEmpty()) continue;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        bat::parseP2pBlocklistInto(QString::fromUtf8(file.readAll()), filter, &count);
    }
    m_session.set_ip_filter(filter);
    if (m_direct) m_direct->set_ip_filter(filter);
    m_ipFilterCount = count;
}

void SessionManager::clearIpFilter()
{
    m_ipFilterPath.clear();
    m_autoBlocklistPath.clear();
    m_ipFilterCount = 0;
    m_session.set_ip_filter(lt::ip_filter());
    if (m_direct) m_direct->set_ip_filter(lt::ip_filter());
}

QString SessionManager::ipFilterPath() const { return m_ipFilterPath; }
int SessionManager::ipFilterCount() const { return m_ipFilterCount; }
