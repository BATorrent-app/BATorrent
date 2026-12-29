// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// SessionManager: alert-handling slice. processAlerts() pumps the libtorrent
// alert queue and dispatches one handler per alert type. This is the engine's
// event core (and historically its crash epicenter: every handler guards its
// libtorrent handle before touching it). Split out of sessionmanager.cpp
// verbatim; no behaviour change. cachedStatus() stays in core (general helper).

#include "torrent/sessionmanager.h"
#include "torrent/sessionresume.h"
#include "torrent/magnettrackers.h"
#include "services/platform/logger.h"
#include "services/platform/translator.h"

#include <libtorrent/session_stats.hpp>
#include <libtorrent/torrent_info.hpp>
#include <QString>
#include <QSettings>
#include <QDebug>
#include <QDateTime>
#include <QTimer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <set>
#include <sstream>
#include <utility>
#ifdef BAT_LIBTORRENT_FORK
#include <libtorrent/aux_/ip_helpers.hpp>   // fork-only geo-locality hook
#endif

void SessionManager::processAlerts()
{
    // Cap work per tick so an alert storm can't freeze the GUI thread. Alerts
    // stay valid until the *next* pop_alerts: drain the current batch across
    // zero-delay ticks instead of dropping mid-batch. Each session has its
    // own batch (the direct one, see sessionmanager_route.cpp).
    if (m_alertDrain.empty())
        m_session.pop_alerts(&m_alertDrain);
    if (m_direct && m_alertDrainDirect.empty())
        m_direct->pop_alerts(&m_alertDrainDirect);

    constexpr size_t kMaxPerTick = 1000;
    const size_t queued = m_alertDrain.size() + m_alertDrainDirect.size();
    if (queued > kMaxPerTick) {
        static qint64 lastStormLog = 0;
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        if (now - lastStormLog >= 5) {
            qWarning() << "[session] alert storm:" << queued
                       << "queued, processing" << kMaxPerTick << "this tick";
            lastStormLog = now;
        }
    }

    // A rename lives only in resume data, so a crash before the next save puts
    // the old name back. Coalesced: a finished pack renames every file at once.
    std::set<lt::torrent_handle> renamed;
    const size_t n = std::min(m_alertDrain.size(), kMaxPerTick);
    for (size_t i = 0; i < n; ++i) dispatchAlert(m_alertDrain[i], false, renamed);
    m_alertDrain.erase(m_alertDrain.begin(), m_alertDrain.begin() + static_cast<std::ptrdiff_t>(n));
    const size_t nd = std::min(m_alertDrainDirect.size(), kMaxPerTick - n);
    for (size_t i = 0; i < nd; ++i) dispatchAlert(m_alertDrainDirect[i], true, renamed);
    m_alertDrainDirect.erase(m_alertDrainDirect.begin(),
                             m_alertDrainDirect.begin() + static_cast<std::ptrdiff_t>(nd));
    for (const auto &h : renamed) stageResumeSave(h);

    // Don't keep pumping after quit was requested: otherwise smoke/exit and a
    // user close can sit behind thousands of resume/check alerts.
    if ((!m_alertDrain.empty() || !m_alertDrainDirect.empty()) && !m_alertDrainScheduled
            && !QCoreApplication::closingDown()) {
        m_alertDrainScheduled = true;
        QTimer::singleShot(0, this, [this]() {
            m_alertDrainScheduled = false;
            processAlerts();
        });
    }
}

void SessionManager::dispatchAlert(lt::alert *a, bool fromDirect, std::set<lt::torrent_handle> &renamed)
{
      try {
        if (auto *su = lt::alert_cast<lt::state_update_alert>(a)) { onStateUpdate(su); return; }
        if (auto *ss = lt::alert_cast<lt::session_stats_alert>(a)) {
            static const int waiting = lt::find_metric_idx("peer.num_peers_half_open");
            if (waiting >= 0) (fromDirect ? m_dialWaitingDirect : m_dialWaiting) = int(ss->counters()[waiting]);
            return;
        }
        // a magnet waiting in the Add window is only here for its metadata
        if (!m_staged.empty()) {
            if (auto *ta = dynamic_cast<lt::torrent_alert *>(a); ta && isStaged(ta->handle)) {
                if (auto *mr = lt::alert_cast<lt::metadata_received_alert>(a)) onStagedMetadata(mr->handle);
                return;
            }
        }
        if (auto *fa = lt::alert_cast<lt::torrent_finished_alert>(a)) onTorrentFinished(fa);
        if (auto *ea = lt::alert_cast<lt::torrent_error_alert>(a)) onTorrentError(ea);
        if (auto *fe = lt::alert_cast<lt::file_error_alert>(a)) onFileError(fe);
        if (auto *sm = lt::alert_cast<lt::storage_moved_failed_alert>(a)) onStorageMovedFailed(sm);
        // the port indicator and the external address are the main session's:
        // the direct one listens on a port of its own, outside the VPN
        if (!fromDirect) {
            if (auto *lf = lt::alert_cast<lt::listen_failed_alert>(a)) onListenFailed(lf);
            if (lt::alert_cast<lt::listen_succeeded_alert>(a)) onListenSucceeded();
            if (lt::alert_cast<lt::portmap_alert>(a)) onPortmapSucceeded();
            if (lt::alert_cast<lt::portmap_error_alert>(a)) onPortmapFailed();
        } else if (auto *lf = lt::alert_cast<lt::listen_failed_alert>(a)) {
            qWarning() << "[session] direct session can't listen:" << lf->message().c_str();
        }
        if (auto *mf = lt::alert_cast<lt::metadata_failed_alert>(a)) onMetadataFailed(mf);
        if (auto *rd = lt::alert_cast<lt::save_resume_data_alert>(a)) onResumeDataReady(rd);
        if (auto *rf = lt::alert_cast<lt::save_resume_data_failed_alert>(a)) onResumeDataFailed(rf);
        if (auto *pf = lt::alert_cast<lt::piece_finished_alert>(a)) onPieceFinished(pf);
        if (auto *ad = lt::alert_cast<lt::alerts_dropped_alert>(a)) onAlertsDropped(ad);
        if (auto *fr = lt::alert_cast<lt::fastresume_rejected_alert>(a)) onFastresumeRejected(fr);
        if (auto *tc = lt::alert_cast<lt::torrent_checked_alert>(a)) onTorrentChecked(tc);
        if (auto *mr = lt::alert_cast<lt::metadata_received_alert>(a)) onMetadataReceived(mr);
        if (auto *fc = lt::alert_cast<lt::file_completed_alert>(a)) onFileCompleted(fc);
        if (auto *rn = lt::alert_cast<lt::file_renamed_alert>(a)) renamed.insert(rn->handle);
        if (auto *tr = lt::alert_cast<lt::torrent_removed_alert>(a)) onTorrentRemovedAlert(tr);
#ifdef BAT_LIBTORRENT_FORK
        if (!fromDirect)
            if (auto *xi = lt::alert_cast<lt::external_ip_alert>(a)) onExternalIp(xi);
#endif
      } catch (const std::exception &e) {
        qWarning() << "[session] alert processing exception:" << e.what();
      } catch (...) {
        qWarning() << "[session] alert processing: unknown exception caught";
      }
}

void SessionManager::onStateUpdate(const lt::state_update_alert *su)
{
    // Status snapshots arrive in one batch per post_torrent_updates(),
    // refreshing every cache entry at once. This is what makes the UI
    // 1/Nth as expensive as polling each handle individually.
    for (const auto &st : su->status) {
        // just switched sessions (finishRouteMove): not until it has caught up
        if (auto c = m_routeCarry.find(st.handle); c != m_routeCarry.end()) {
            if (st.total_done < c->second.first
                    && QDateTime::currentSecsSinceEpoch() < c->second.second)
                continue;
            m_routeCarry.erase(c);
        }
        m_statusCache[st.handle] = st;
        // Deferred .!bt strip for files already 100% on resume.
        // Storage is bound by the time we get here, so file_progress
        // is safe: gate on metadata + has_storage just in case.
        auto it = m_pendingResumeStripCheck.find(st.handle);
        if (it != m_pendingResumeStripCheck.end() && st.has_metadata) {
            try {
                if (auto ti = st.handle.torrent_file()) {
                    std::vector<std::int64_t> progress;
                    st.handle.file_progress(progress,
                        lt::torrent_handle::piece_granularity);
                    const auto &fs = ti->files();
                    const int n = static_cast<int>(progress.size());
                    for (int i = 0; i < n; ++i) {
                        lt::file_index_t idx(i);
                        if (progress[i] != fs.file_size(idx)) continue;
                        dropIncompleteSuffix(st.handle, idx);
                    }
                }
            } catch (const std::exception &) {
                // Storage still not ready: retry on next tick.
                continue;
            }
            m_pendingResumeStripCheck.erase(it);
        }
    }
}

void SessionManager::onStorageMovedFailed(const lt::storage_moved_failed_alert *sm)
{
    emit torrentError(QString::fromStdString(sm->message()));
    // Partial moves leave libtorrent's piece map out of sync with
    // disk; a recheck is the only safe recovery.
    if (sm->handle.is_valid())
        sm->handle.force_recheck();
}

void SessionManager::onListenFailed(const lt::listen_failed_alert *lf)
{
    emit torrentError(QString::fromStdString(lf->message()));
    m_listenOk = false;
    updatePortStatus();
}

void SessionManager::onListenSucceeded()
{
    m_listenOk = true;
    updatePortStatus();
}

void SessionManager::onPortmapSucceeded()
{
    m_portmapOk = true;
    updatePortStatus();
}

void SessionManager::onPortmapFailed()
{
    m_portmapOk = false;
    updatePortStatus();
}

void SessionManager::onMetadataFailed(const lt::metadata_failed_alert *mf)
{
    emit torrentError(QString::fromStdString(mf->message()));
}

void SessionManager::onResumeDataReady(const lt::save_resume_data_alert *rd)
{
    // Async resume-data persistence: write the buffer the moment the
    // alert arrives, decrement the outstanding counter so
    // flushResumeDataBlocking() and other callers can tell when every
    // request has been serviced.
    persistResumeAlert(rd);
    if (m_resumeOutstanding > 0) --m_resumeOutstanding;
    // a torrent switching between the VPN and the direct session
    if (auto it = m_routeMoves.find(rd->handle); it != m_routeMoves.end()) {
        const bool direct = it->second;
        m_routeMoves.erase(it);
        finishRouteMove(rd->handle, rd->params, direct);
    }
}

void SessionManager::onResumeDataFailed(const lt::save_resume_data_failed_alert *rf)
{
    if (m_resumeOutstanding > 0) --m_resumeOutstanding;
    if (auto it = m_routeMoves.find(rf->handle); it != m_routeMoves.end()) {
        m_routeMoves.erase(it);
        qWarning() << "[session] route switch dropped: no resume data:" << rf->message().c_str();
        const int i = static_cast<int>(std::find(m_torrents.begin(), m_torrents.end(), rf->handle) - m_torrents.begin());
        if (i < static_cast<int>(m_torrents.size()))
            setTorrentDirect(i, m_directHandles.count(rf->handle) > 0);   // saved choice back to where it is
    }
}

void SessionManager::onPieceFinished(const lt::piece_finished_alert *pf)
{
    // Piece just verified: opportunistically save resume data for this
    // torrent so a crash before the next 5-min tick doesn't force a
    // full re-hash on the next launch. Rate-limited per handle (60 s)
    // so a fast torrent doesn't hammer the disk; with the limit, the
    // worst case is ~1 resume write per minute per active download.
    if (!pf->handle.is_valid()) return;
    if (const auto s = m_streamed.find(pf->handle); s != m_streamed.end())
        emit pieceFinished(s->second, int(static_cast<int>(pf->piece_index)));
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    auto it = m_lastResumeSaveAt.find(pf->handle);
    if (it == m_lastResumeSaveAt.end() || now - it->second >= 60) {
        pf->handle.save_resume_data(lt::torrent_handle::save_info_dict);
        m_lastResumeSaveAt[pf->handle] = now;
        ++m_resumeOutstanding;
    }
}

void SessionManager::onAlertsDropped(const lt::alerts_dropped_alert *ad)
{
    // Alert queue overflow: critical: alerts were silently dropped.
    // Means our alert_queue_size was too small or processing too slow.
    qWarning() << "[session] CRITICAL: alerts were dropped! Bitmask:"
               << QString::number(ad->dropped_alerts.to_ulong(), 16);
}

void SessionManager::onFastresumeRejected(const lt::fastresume_rejected_alert *fr)
{
    // Resume data was rejected (corrupt, version mismatch, missing
    // files). qBittorrent logs this and sets a missing-files flag;
    // without handling it we get undefined behavior at startup.
    qWarning() << "[session] fastresume rejected:"
               << QString::fromStdString(fr->message());
    if (fr->handle.is_valid())
        fr->handle.force_recheck();
}

void SessionManager::onTorrentChecked(const lt::torrent_checked_alert *tc)
{
    // Recheck completed: the torrent is back in a consistent state.
    // Re-populate the status cache so queue/auto-pause logic sees the
    // real state instead of the stale pre-recheck snapshot.
    if (tc->handle.is_valid()) {
        m_statusCache[tc->handle] = tc->handle.status();
        qDebug() << "[session] recheck completed for torrent";
    }
}

void SessionManager::onMetadataReceived(const lt::metadata_received_alert *mr)
{
    if (!mr->handle.is_valid()) return;
    if (isStaged(mr->handle)) { onStagedMetadata(mr->handle); return; }
    handleMetadata(mr->handle);
}

void SessionManager::handleMetadata(const lt::torrent_handle &h)
{
    // Added paused before its metadata: now it has the file list, the pause
    // the person asked for takes effect.
    if (m_pauseOnMetadata.erase(h)) {
        h.pause();
        h.unset_flags(lt::torrent_flags::upload_mode);
    }
    // Magnet just got its metadata: file list is now known, so apply
    // the .!bt suffix to each file.
    auto ti = h.torrent_file();
    if (ti) {
        const auto &files = ti->files();
        for (lt::file_index_t i(0); i < files.end_file(); ++i) {
            std::string original = files.file_path(i);
            if (original.size() >= 4
                && original.compare(original.size() - 4, 4, ".!bt") == 0)
                continue;
            h.rename_file(i, original + ".!bt");
        }
        // Magnet turned out to be private (BEP-27): apply the same discovery
        // blackout addTorrent gives private .torrent files, and take back the
        // public trackers addMagnet injected.
        if (ti->priv()) {
            h.set_flags(lt::torrent_flags::disable_dht
                                 | lt::torrent_flags::disable_lsd
                                 | lt::torrent_flags::disable_pex);
            std::vector<lt::announce_entry> trackers = h.trackers();
            const auto &pub = bat::publicTrackers();
            trackers.erase(std::remove_if(trackers.begin(), trackers.end(),
                [&pub](const lt::announce_entry &ae) {
                    return std::find(pub.begin(), pub.end(), ae.url) != pub.end();
                }), trackers.end());
            h.replace_trackers(trackers);
        }
    }
    // Hybrid magnet: the add-time .resume is keyed by the URI's v1 hash, but
    // from here on resume data persists under get_best() (v2): drop the
    // stale file so the next launch doesn't double-load the torrent.
    if (auto mit = m_magnetHashes.find(h); mit != m_magnetHashes.end()) {
        const QString best = QString::fromStdString(
            (std::ostringstream() << h.status().info_hashes.get_best()).str());
        if (best != mit->second) {
            const QString oldHash = mit->second;
            QFile::remove(QDir(resumeDataDir()).filePath(oldHash + ".resume"));
            // Every add-time map is keyed by the URI's v1 hash; from here the
            // torrent is known by get_best() (v2). Rekey them or the completion
            // path looks up the v2 hash, misses, and (e.g.) never moves the
            // finished data out of the temp dir to the chosen save path.
            auto rekey = [&](auto &map) {
                if (auto v = map.find(oldHash); v != map.end()) {
                    map[best] = v.value();
                    map.erase(v);
                }
            };
            rekey(m_torrentIntendedPath);
            rekey(m_coverHints);
            rekey(m_perTorrentStopAfter);
            {   // the VPN-or-direct choice is kept by hash too
                QSettings s("BATorrent", "BATorrent");
                const QString oldKey = "torrentDirect/" + oldHash;
                if (s.contains(oldKey)) { s.setValue("torrentDirect/" + best, s.value(oldKey)); s.remove(oldKey); }
            }
            mit->second = best;
        }
    }
    stageResumeSave(h);   // persist the magnet now it has metadata
    scanTorrentForThreats(h, QString::fromStdString(h.status().name));
}

void SessionManager::onFileCompleted(const lt::file_completed_alert *fc)
{
    // File done: drop the .!bt suffix so the file appears with its
    // final name in the file manager and media server scans. The
    // path libtorrent returns here is the *current* renamed path
    // (still suffixed), so we have to strip the ".!bt" ourselves
    // before renaming; otherwise the call is a no-op.
    if (fc->handle.is_valid()) dropIncompleteSuffix(fc->handle, fc->index);
}

void SessionManager::dropIncompleteSuffix(const lt::torrent_handle &h, lt::file_index_t file)
{
    const auto ti = h.torrent_file();
    if (!ti) return;
    std::string name = ti->files().file_path(file);
    if (!SessionResume::stripIncompleteSuffix(name)) return;

    const QString savePath = QString::fromStdString(h.status(lt::torrent_handle::query_save_path).save_path);
    const QString plain = QDir(savePath).filePath(QDir::fromNativeSeparators(QString::fromStdString(name)));
    const QString bt = plain + QLatin1String(SessionResume::kIncompleteSuffix);
    if (SessionResume::renameBlocked(bt)) {
        // Usually the player, on the file that just finished. If the app closes
        // first, the pass over resumed torrents does it next time.
        if (m_openWhenFinished.empty())
            QTimer::singleShot(3000, this, [this] {
                const auto waiting = std::exchange(m_openWhenFinished, {});
                for (const auto &[handle, index] : waiting)
                    try {
                        if (handle.is_valid()) dropIncompleteSuffix(handle, index);
                    } catch (const std::exception &e) {
                        qWarning() << "[session] rename after close:" << e.what();
                    }
            });
        m_openWhenFinished.insert({ h, file });
        return;
    }
    const QFileInfo p(plain), b(bt);
    if (SessionResume::isLeftoverCopy({ p.isFile(), p.size(), b.isFile(), b.size() }, ti->files().file_size(file))) {
        qInfo() << "[session] an unfinished copy goes to the trash:" << plain << p.size();
        if (!QFile::moveToTrash(plain)) return;
    }
    h.rename_file(file, name);
}

#ifdef BAT_LIBTORRENT_FORK
void SessionManager::onExternalIp(const lt::external_ip_alert *ea)
{
    // libtorrent learns our public IP from peers/trackers. IPv4 only: the
    // GeoIP DB is IPv4, and a v6 self-address can't seed the v4 classifier.
    const lt::address &a = ea->external_address;
    if (!a.is_v4()) return;
    m_externalIp = a.to_v4().to_uint();
    tryInstallGeoClassifier();
}

void SessionManager::tryInstallGeoClassifier()
{
    if (m_geoInstalled || m_externalIp == 0 || !m_geoIp.ready()) return;

    char cc[2];
    if (!m_geoIp.db()->lookup(m_externalIp, cc)) return;   // our IP not in the DB

    // Capture the DB by shared_ptr so it outlives this provider if need be, and
    // the country as two chars (no per-call allocation). The classifier runs on
    // libtorrent's thread inside compare_peer; the DB is immutable post-load.
    auto db = m_geoIp.db();
    const char c0 = cc[0], c1 = cc[1];
    lt::aux::set_geo_local_fn([db, c0, c1](lt::address const &a) -> bool {
        return a.is_v4() && db->inCountry(a.to_v4().to_uint(), c0, c1);
    });
    m_geoInstalled = true;
    Logger::instance().log(Logger::Info,
        QStringLiteral("GeoIP: same-country peer biasing active (%1)")
            .arg(QString::fromLatin1(cc, 2)));
}
#endif

