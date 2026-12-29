// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// SessionManager: torrents that go around the in-app VPN (HighPriest #43).
// libtorrent's proxy is one per session, so a torrent that skips the VPN
// lives in a second session, made the first time one needs it. That session
// gets every setting the main one gets (applySettings) except the ones that
// pick the route: proxy, interfaces, listen port, announce port. Those it
// takes from the network as it is with the VPN off (applyDirectRoute). The
// global speed limits are shared between the two (balanceRateLimits).

#include "torrent/sessionmanager.h"
#include "torrent/sessionconfig.h"

#include <libtorrent/settings_pack.hpp>
#include <libtorrent/version.hpp>
#include <libtorrent/torrent_flags.hpp>
#include <QAbstractSocket>
#include <QDateTime>
#include <QDebug>
#include <QNetworkInterface>
#include <QSettings>
#include <QTimer>
#include <algorithm>
#include <sstream>

namespace {

QString hashOf(const lt::add_torrent_params &atp)
{
    const lt::info_hash_t ih = atp.ti ? atp.ti->info_hashes() : atp.info_hashes;
    return QString::fromStdString((std::ostringstream() << ih.get_best()).str());
}

QString routeKey(const QString &hash) { return QStringLiteral("torrentDirect/") + hash; }

bool savedDirect(const QString &hash)
{
    return QSettings(QStringLiteral("BATorrent"), QStringLiteral("BATorrent"))
        .value(routeKey(hash), false).toBool();
}

void saveDirect(const QString &hash, bool direct)
{
    QSettings s(QStringLiteral("BATorrent"), QStringLiteral("BATorrent"));
    if (direct) s.setValue(routeKey(hash), true);
    else s.remove(routeKey(hash));
}

// the settings that decide which way a session's traffic goes; the direct
// session never takes them from the main one
const int kRouteKeys[] = {
    lt::settings_pack::listen_interfaces,
    lt::settings_pack::outgoing_interfaces,
    lt::settings_pack::listen_system_port_fallback,
    lt::settings_pack::proxy_type,
    lt::settings_pack::proxy_hostname,
    lt::settings_pack::proxy_port,
    lt::settings_pack::proxy_username,
    lt::settings_pack::proxy_password,
    lt::settings_pack::proxy_peer_connections,
    lt::settings_pack::proxy_tracker_connections,
    lt::settings_pack::proxy_hostnames,
#if LIBTORRENT_VERSION_NUM >= 20011
    lt::settings_pack::announce_port,
#endif
    // shared out by balanceRateLimits
    lt::settings_pack::download_rate_limit,
    lt::settings_pack::upload_rate_limit,
};

// Its own port: the main session keeps the one the user set (and forwarded).
int directListenPort()
{
    QSettings s(QStringLiteral("BATorrent"), QStringLiteral("BATorrent"));
    int port = s.value(QStringLiteral("directListenPort"), 0).toInt();
    if (port <= 0 || SessionConfig::portReserved(port)) {   // nobody sets this one by hand
        port = SessionConfig::randomListenPort();
        s.setValue(QStringLiteral("directListenPort"), port);
    }
    return port;
}

QString interfaceAddress(const QString &name)
{
    if (name.isEmpty()) return QStringLiteral("0.0.0.0");
    QNetworkInterface ni = QNetworkInterface::interfaceFromName(name);
    if (!ni.isValid()) {
        for (const QNetworkInterface &cand : QNetworkInterface::allInterfaces())
            if (cand.humanReadableName() == name) { ni = cand; break; }
    }
    for (const auto &entry : ni.addressEntries())
        if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol) return entry.ip().toString();
    return QStringLiteral("0.0.0.0");
}

} // namespace

lt::session &SessionManager::sessionOf(const lt::torrent_handle &h)
{
    return (m_direct && m_directHandles.count(h)) ? *m_direct : m_session;
}

lt::session &SessionManager::directSession()
{
    if (m_direct) return *m_direct;
    lt::session_params sp;
    sp.settings = m_session.get_settings();
    // nothing of the VPN's route, not even for the moment before
    // applyDirectRoute: no torrent is in it yet, but the DHT starts at once
    sp.settings.set_int(lt::settings_pack::proxy_type, lt::settings_pack::none);
    sp.settings.set_str(lt::settings_pack::outgoing_interfaces, "");
    sp.settings.set_str(lt::settings_pack::listen_interfaces,
                        SessionConfig::listenInterfaces(QStringLiteral("0.0.0.0"), directListenPort(), m_forceIpv4)
                            .toStdString());
    sp.settings.set_int(lt::settings_pack::download_rate_limit, 0);
    sp.settings.set_int(lt::settings_pack::upload_rate_limit, 0);
    m_direct = std::make_unique<lt::session>(std::move(sp));
    m_direct->set_ip_filter(m_session.get_ip_filter());
    applyDirectRoute();
    balanceRateLimits();
    qInfo() << "[session] direct session up on port" << directListenPort();
    return *m_direct;
}

lt::session &SessionManager::sessionForNew(const QString &hash)
{
    return savedDirect(hash) ? directSession() : m_session;
}

lt::torrent_handle SessionManager::addToSession(const lt::add_torrent_params &atp)
{
    lt::session &s = sessionForNew(hashOf(atp));
    lt::torrent_handle h = s.add_torrent(atp);
    if (&s != &m_session) m_directHandles.insert(h);
    return h;
}

void SessionManager::applySettings(const lt::settings_pack &pack)
{
    lt::settings_pack p = pack;
    const bool down = p.has_val(lt::settings_pack::download_rate_limit);
    const bool up = p.has_val(lt::settings_pack::upload_rate_limit);
    if (down) m_totalDownLimit = p.get_int(lt::settings_pack::download_rate_limit);
    if (up) m_totalUpLimit = p.get_int(lt::settings_pack::upload_rate_limit);
    if (p.has_val(lt::settings_pack::connection_speed))
        m_dialRate = m_dialCeiling = p.get_int(lt::settings_pack::connection_speed);
    if (m_direct) {
        // one limit for both: shared out below instead of given whole to each
        if (down) p.clear(lt::settings_pack::download_rate_limit);
        if (up) p.clear(lt::settings_pack::upload_rate_limit);
    }
    m_session.apply_settings(p);
    if (!m_direct) return;
    lt::settings_pack d = p;
    for (int k : kRouteKeys) d.clear(k);
    m_direct->apply_settings(d);
    if (down || up) balanceRateLimits();
}

void SessionManager::applyDirectRoute()
{
    if (!m_direct) return;
    // the user's own proxy, if any: what every torrent would use with the VPN off
    lt::settings_pack d = m_proxy.settings(m_anonymousMode);
    if (m_ptMode) {
        d.set_bool(lt::settings_pack::enable_lsd, false);
        d.set_bool(lt::settings_pack::anonymous_mode, true);
    }
#if LIBTORRENT_VERSION_NUM >= 20011
    d.set_int(lt::settings_pack::announce_port, 0);
#endif
    d.set_str(lt::settings_pack::outgoing_interfaces, m_outgoingInterface.toStdString());
    d.set_str(lt::settings_pack::listen_interfaces,
              SessionConfig::listenInterfaces(interfaceAddress(m_outgoingInterface), directListenPort(),
                                              m_forceIpv4).toStdString());
    // a random port of our own: if it is taken, any other will do
    d.set_bool(lt::settings_pack::listen_system_port_fallback, true);
    m_direct->apply_settings(d);
}

void SessionManager::balanceRateLimits()
{
    if (!m_direct) return;
    // What each session moves now, plus half of what is left over: the one
    // that is busy takes the room the other is not using. Both full: they
    // drift toward half each, so neither keeps a share it was handed once.
    auto split = [this](qint64 limit, bool down, int key) {
        qint64 mainRate = 0, directRate = 0;
        for (const auto &h : m_torrents) {
            if (!h.is_valid()) continue;
            const lt::torrent_status st = cachedStatus(h);
            const qint64 r = down ? st.download_payload_rate : st.upload_payload_rate;
            (m_directHandles.count(h) ? directRate : mainRate) += r;
        }
        qint64 mainShare = 0, directShare = 0;
        if (limit > 0) {
            const qint64 floor = std::max<qint64>(limit / 20, 1024);
            const qint64 spare = limit - mainRate - directRate;
            if (spare > limit / 10) {
                mainShare = mainRate + spare / 2;
            } else {
                const qint64 cur = m_session.get_settings().get_int(key);
                const qint64 half = limit / 2;
                mainShare = (cur > 0 ? cur : half) + ((half - (cur > 0 ? cur : half)) / 10);
            }
            mainShare = std::clamp(mainShare, floor, limit - floor);
            directShare = limit - mainShare;
        }
        const int curMain = m_session.get_settings().get_int(key);
        const int curDirect = m_direct->get_settings().get_int(key);
        const auto differs = [limit](qint64 a, qint64 b) { return std::llabs(a - b) > std::max<qint64>(limit / 50, 1024); };
        if (limit <= 0 ? (curMain != 0 || curDirect != 0) : (differs(curMain, mainShare) || differs(curDirect, directShare))) {
            lt::settings_pack m, d;
            m.set_int(key, int(mainShare));
            d.set_int(key, int(directShare));
            m_session.apply_settings(m);
            m_direct->apply_settings(d);
        }
    };
    split(m_totalDownLimit, true, lt::settings_pack::download_rate_limit);
    split(m_totalUpLimit, false, lt::settings_pack::upload_rate_limit);
}

void SessionManager::paceDialing()
{
    const int rate = SessionConfig::dialRate(m_dialWaiting + m_dialWaitingDirect, m_dialRate, m_dialCeiling);
    if (rate == m_dialRate) return;
    m_dialRate = rate;
    // one router behind both sessions: a trickle is shared between them
    const int each = m_direct && rate < m_dialCeiling ? std::max(1, rate / 2) : rate;
    lt::settings_pack p;
    p.set_int(lt::settings_pack::connection_speed, each);
    m_session.apply_settings(p);
    if (m_direct) m_direct->apply_settings(p);
}

std::pair<int, int> SessionManager::downloadLimitShares() const
{
    const int m = m_session.get_settings().get_int(lt::settings_pack::download_rate_limit);
    const int d = m_direct ? m_direct->get_settings().get_int(lt::settings_pack::download_rate_limit) : 0;
    return { m, d };
}

bool SessionManager::torrentDirect(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_torrents.size())) return false;
    const lt::torrent_handle &h = m_torrents[index];
    if (auto it = m_routeMoves.find(h); it != m_routeMoves.end()) return it->second;
    return m_directHandles.count(h) > 0;
}

bool SessionManager::setTorrentDirect(int index, bool direct)
{
    if (index < 0 || index >= static_cast<int>(m_torrents.size())) return false;
    const lt::torrent_handle h = m_torrents[index];
    if (!h.is_valid()) return false;
    const QString hash = torrentHash(index);
    if (auto it = m_routeMoves.find(h); it != m_routeMoves.end()) {
        it->second = direct;                // finishRouteMove reads it when the data comes
        saveDirect(hash, direct);
        return true;
    }
    if ((m_directHandles.count(h) > 0) == direct) { saveDirect(hash, direct); return true; }
    qInfo().noquote() << "[session] route" << hash.left(8) << (direct ? "direct" : "through the VPN");
    // saved now: a restart before the switch lands loads it on the new side
    saveDirect(hash, direct);
    m_routeMoves[h] = direct;
    h.save_resume_data(lt::torrent_handle::save_info_dict);
    ++m_resumeOutstanding;
    return true;
}

void SessionManager::finishRouteMove(const lt::torrent_handle &from, lt::add_torrent_params atp, bool direct)
{
    const auto pos = std::find(m_torrents.begin(), m_torrents.end(), from);
    if (pos == m_torrents.end()) return;                  // removed meanwhile
    const bool wasDirect = m_directHandles.count(from) > 0;
    if (wasDirect == direct) return;                      // switched back before the data came
    const QString hash = hashOf(atp);
    const bool wasRunning = !(atp.flags & lt::torrent_flags::paused);
    // Added paused: the old session still has the files open until it lets
    // go of the torrent (its torrent_removed_alert), then this one resumes.
    atp.flags |= lt::torrent_flags::paused;
    atp.flags &= ~lt::torrent_flags::auto_managed;
    // resume data doesn't carry it, and without it the session's state
    // updates leave this torrent out: the list would show it frozen
    atp.flags |= lt::torrent_flags::update_subscribe;
    lt::torrent_handle nh;
    try {
        nh = (direct ? directSession() : m_session).add_torrent(atp);
    } catch (const std::exception &e) {
        qWarning() << "[session] route switch failed:" << e.what();
        saveDirect(hash, wasDirect);
        return;
    }
    // what the old handle had moved this run still counts in the totals
    const lt::torrent_status st = cachedStatus(from);
    m_globalDownBase += st.total_payload_download;
    m_globalUpBase += st.total_payload_upload;

    try { sessionOf(from).remove_torrent(from); } catch (const std::exception &) {}
    m_directHandles.erase(from);
    if (direct) m_directHandles.insert(nh);
    *pos = nh;
    rekeyHandle(from, nh);
    lt::torrent_status carried = st;
    carried.handle = nh;
    m_statusCache[nh] = carried;
    m_routeCarry[nh] = { st.total_done, QDateTime::currentSecsSinceEpoch() + 10 };
    m_routeHandover[hash] = { nh, wasRunning };
    emit torrentsUpdated();
}

void SessionManager::rekeyHandle(const lt::torrent_handle &from, const lt::torrent_handle &to)
{
    auto moveKey = [&](auto &map) {
        auto it = map.find(from);
        if (it == map.end()) return;
        auto v = std::move(it->second);
        map.erase(it);
        map[to] = std::move(v);
    };
    auto moveSet = [&](std::set<lt::torrent_handle> &set) {
        if (set.erase(from)) set.insert(to);
    };
    m_statusCache.erase(from);
    moveKey(m_lastFastAt);
    moveKey(m_lastResumeSaveAt);
    moveKey(m_faultCount);
    moveKey(m_faultLastAt);
    moveKey(m_magnetHashes);
    moveKey(m_magnetAddedAt);
    moveKey(m_streamWindows);
    moveKey(m_streamed);
    moveSet(m_pendingResumeStripCheck);
    // a finished file still open: the pass over the new handle takes it from here
    for (auto it = m_openWhenFinished.begin(); it != m_openWhenFinished.end();) {
        if (it->first != from) { ++it; continue; }
        it = m_openWhenFinished.erase(it);
        m_pendingResumeStripCheck.insert(to);
    }
    moveSet(m_queuePaused);
    moveSet(m_killSwitchPaused);
    moveSet(m_pauseOnMetadata);
}

void SessionManager::onTorrentRemovedAlert(const lt::torrent_removed_alert *tr)
{
    const QString hash = QString::fromStdString((std::ostringstream() << tr->info_hashes.get_best()).str());
    auto it = m_routeHandover.find(hash);
    if (it == m_routeHandover.end()) return;
    const auto [nh, resume] = it.value();
    m_routeHandover.erase(it);
    if (!resume) return;
    // a moment for the old session's disk thread to close the files
    QTimer::singleShot(1000, this, [this, nh = nh]() {
        if (nh.is_valid() && std::find(m_torrents.begin(), m_torrents.end(), nh) != m_torrents.end())
            nh.resume();
    });
}
