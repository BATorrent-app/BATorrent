// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef QMLSESSIONBRIDGE_H
#define QMLSESSIONBRIDGE_H

#include "services/games/seenprocesses.h"
#include "torrent/types.h"
#include "bridges/bridgecommon.h"
#include "bridges/session/resumerecords.h"
#include "services/integrations/gameinstall.h"

#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <functional>
#include <memory>

class HttpDownloadManager;
class QNetworkAccessManager;
class PlayLog;
struct AddOptions;
class AchievementLedger;
class AchievementService;
class AchievementWatch;
class MediaGuard;

class QmlSessionBridge : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList watchlist READ watchlist NOTIFY watchlistChanged)   // saved titles ("My List")
    Q_PROPERTY(int torrentCount READ torrentCount NOTIFY statsChanged)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY statsChanged)
    Q_PROPERTY(int downloadingCount READ downloadingCount NOTIFY statsChanged)
    Q_PROPERTY(int seedingCount READ seedingCount NOTIFY statsChanged)
    Q_PROPERTY(int pausedCount READ pausedCount NOTIFY statsChanged)
    Q_PROPERTY(int completedCount READ completedCount NOTIFY statsChanged)
    Q_PROPERTY(int queuedCount READ queuedCount NOTIFY statsChanged)
    Q_PROPERTY(int problemCount READ problemCount NOTIFY statsChanged)
    Q_PROPERTY(QString totalDownSpeed READ totalDownSpeed NOTIFY statsChanged)
    Q_PROPERTY(QString totalUpSpeed READ totalUpSpeed NOTIFY statsChanged)
    Q_PROPERTY(QString freeDiskSpace READ freeDiskSpace NOTIFY statsChanged)
    Q_PROPERTY(double diskUsedFraction READ diskUsedFraction NOTIFY statsChanged)
    // The distinct volumes torrents actually save to (default + per-category
    // paths): each { name, free, usedFraction }. Multi-HD users see all of them.
    Q_PROPERTY(QVariantList diskVolumes READ diskVolumes NOTIFY statsChanged)
    // currently-downloading torrents (cover/name/%/speed) for the nav-rail mini card
    Q_PROPERTY(QVariantList activeDownloads READ activeDownloads NOTIFY statsChanged)
    // seeding torrents (cover/name/↑speed/ratio): nav-rail card fallback when nothing's downloading
    Q_PROPERTY(QVariantList seedingTransfers READ seedingTransfers NOTIFY statsChanged)
    // continue watching/playing (resume): the nav-rail slot's content on the Downloads tab
    Q_PROPERTY(QVariantList resumeItems READ resumeItems NOTIFY statsChanged)
    // A film is on: the resume list, out of sight behind it, waits for it to stop.
    Q_PROPERTY(bool filmPlaying MEMBER m_filmPlaying)
    Q_PROPERTY(QString totalDownloaded READ totalDownloaded NOTIFY statsChanged)
    Q_PROPERTY(QString totalUploaded READ totalUploaded NOTIFY statsChanged)
    Q_PROPERTY(QString globalRatio READ globalRatio NOTIFY statsChanged)
    Q_PROPERTY(QVariantList downloadHistory READ downloadHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList uploadHistory READ uploadHistory NOTIFY historyChanged)
    // per-torrent speed history for the SELECTED torrent (in-memory, fills over
    // time): drives the details-panel background graph.
    Q_PROPERTY(QVariantList selectedDownHistory READ selectedDownHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList selectedUpHistory READ selectedUpHistory NOTIFY historyChanged)

    Q_PROPERTY(QString selectedName READ selectedName NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedSize READ selectedSize NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedHash READ selectedHash NOTIFY selectionChanged)   // abbreviated, for display
    Q_PROPERTY(QString selectedInfoHash READ selectedInfoHash NOTIFY selectionChanged)   // full, for lookups
    // what Copy hands out for the selection: "magnet", "link" (direct
    // downloads), "mixed", or "" with nothing selected
    Q_PROPERTY(QString selectedCopyKind READ selectedCopyKind NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedDownloaded READ selectedDownloaded NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedDownSpeed READ selectedDownSpeed NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedUpSpeed READ selectedUpSpeed NOTIFY selectionChanged)
    // raw rates (bytes/s): the UI colors transfer numbers only when moving
    Q_PROPERTY(int selectedDownRate READ selectedDownRate NOTIFY selectionChanged)
    Q_PROPERTY(int selectedUpRate READ selectedUpRate NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedEta READ selectedEta NOTIFY selectionChanged)
    Q_PROPERTY(int selectedSeeds READ selectedSeeds NOTIFY selectionChanged)
    Q_PROPERTY(int selectedPeers READ selectedPeers NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedRatio READ selectedRatio NOTIFY selectionChanged)
    Q_PROPERTY(double selectedProgress READ selectedProgress NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedUploaded READ selectedUploaded NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedAvailability READ selectedAvailability NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedAdded READ selectedAdded NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedPath READ selectedPath NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedState READ selectedState NOTIFY selectionChanged)
    // the untranslated classification key: selectedState is a display label
    Q_PROPERTY(QString selectedStateKey READ selectedStateKey NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedFilesMissing READ selectedFilesMissing NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedPoster READ selectedPoster NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedDescription READ selectedDescription NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedMetaTitle READ selectedMetaTitle NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedMetaInfo READ selectedMetaInfo NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedForceStart READ selectedForceStart NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedSuperSeeding READ selectedSuperSeeding NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedCompleted READ selectedCompleted NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedDataDone READ selectedDataDone NOTIFY selectionChanged)
    // goes around the in-app VPN (#43): see SessionManager::setTorrentDirect
    Q_PROPERTY(bool selectedDirect READ selectedDirect NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedPaused READ selectedPaused NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedHasArchives READ selectedHasArchives NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedHasVideo READ selectedHasVideo NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList selectedPeerList READ selectedPeerList NOTIFY selectionListsChanged)
    Q_PROPERTY(bool peersLoading READ peersLoading NOTIFY selectionListsChanged)  // true while the first peer build is pending
    Q_PROPERTY(QVariantList selectedFiles READ selectedFiles NOTIFY selectionListsChanged)
    Q_PROPERTY(QVariantList selectedTrackers READ selectedTrackers NOTIFY selectionListsChanged)
    Q_PROPERTY(QVariantMap selectedPieces READ selectedPieces NOTIFY selectionListsChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    // true while removeSelectedRows() is removing more than one row at once:
    // the grid/list transitions check this to skip animating a batch removal
    // (rapid-fire remove/displaced transitions with no time to settle between
    // them is a known Qt Quick view-recycling risk).
    Q_PROPERTY(bool bulkRemoveInProgress READ bulkRemoveInProgress NOTIFY bulkRemoveInProgressChanged)
    Q_PROPERTY(bool altSpeedsActive READ altSpeedsActive NOTIFY altSpeedsActiveChanged)
    Q_PROPERTY(int portStatus READ portStatus NOTIFY portStatusChanged)

public:
    explicit QmlSessionBridge(IEngine *session, MetadataResolver *resolver, QObject *parent = nullptr);
    ~QmlSessionBridge() override;

    int torrentCount() const;
    int activeCount() const;
    int downloadingCount() const;
    int seedingCount() const;
    int pausedCount() const;
    int completedCount() const;
    int queuedCount() const;
    int problemCount() const;
    QString totalDownSpeed() const;
    QString totalUpSpeed() const;
    QString freeDiskSpace() const;
    // The one size formatter. QML needs it for a running total it computes
    // itself; a second implementation in JS would drift from this one.
    Q_INVOKABLE QString humanSize(double bytes) const;
    Q_INVOKABLE qint64 freeSaveBytes() const;   // single source of truth: free bytes on the default save volume
    Q_INVOKABLE double freeBytesAt(const QString &path) const;   // free bytes on the volume holding `path` (-1 unknown)
    Q_INVOKABLE void rememberSavePath(const QString &path);      // MRU "favorite folders" for the add dialogs
    Q_INVOKABLE QVariantList favoriteSavePaths() const;          // [{path,label,free,freeBytes}]
    double diskUsedFraction() const;
    QVariantList diskVolumes() const;
    // Every torrent (hash/name/sizeBytes/size/addedTime/category/paused/seeding),
    // unsorted: the Make Room panel sorts client-side (by size or by age),
    // same pattern as Search's result list.
    Q_INVOKABLE QVariantList makeRoomList() const;
    // Free up space: {disk, freeBytes, rows} for the volume holding `path`
    // (the default save folder when empty), every item on it with its reasons.
    Q_INVOKABLE QVariantMap freeUpSpace(const QString &path) const;
    Q_INVOKABLE void removeTorrentsByHash(const QStringList &hashes, bool deleteFiles);
    Q_INVOKABLE void retryPortMapping();
    // Delete-by-hash so Make Room doesn't have to fight over m_selectedRows:
    // resolves the hash to its current engine index, then removeTorrent().
    Q_INVOKABLE void removeTorrentByHash(const QString &hash, bool deleteFiles, bool permanent);
    QVariantList activeDownloads() const;
    QVariantList seedingTransfers() const;
    QVariantList resumeItems() const;
    QString totalDownloaded() const;
    QString totalUploaded() const;
    QString globalRatio() const;
    QVariantList downloadHistory() const;
    QVariantList uploadHistory() const;
    QVariantList selectedDownHistory() const;
    QVariantList selectedUpHistory() const;

    Q_INVOKABLE void setSelectedRows(const QList<int> &rows);
    // Select a torrent by its info hash (source row). Returns false if it isn't
    // in the model yet: used to focus a torrent just added from Search.
    Q_INVOKABLE bool selectByInfoHash(const QString &infoHash);
    // Keep the stored selection (source-model indices) in sync when a torrent is
    // removed, so a later batch action doesn't hit a different torrent that
    // shifted into the old index.
    void onTorrentRemoved(int index);
    Q_INVOKABLE QList<int> selectedRows() const;
    Q_INVOKABLE void pauseSelected();
    // Every selected item is paused (one or many): the toolbar offers Resume.
    Q_INVOKABLE bool allSelectedPaused() const;
    Q_INVOKABLE void resumeSelected();
    Q_INVOKABLE void removeSelected();
    Q_INVOKABLE void removeSelectedWithFiles();
    Q_INVOKABLE void removeSelectedWithFilesPermanent();   // hard delete, skips Trash
    void removeSelectedRows(bool deleteFiles, bool permanent = false);
    Q_INVOKABLE void pauseAll();
    Q_INVOKABLE void resumeAll();
    Q_INVOKABLE void addTorrentFile(const QString &filePath);
    // Ask the UI to add a .torrent via the add dialog (used by the file-
    // association / CLI / single-instance paths in main.cpp).
    void requestAddTorrentFile(const QString &filePath);
    Q_INVOKABLE void addMagnetUri(const QString &uri, const QString &savePath = QString());
    // Fetch a .torrent from an http(s) URL, then route it through the add flow.
    Q_INVOKABLE void addTorrentUrl(const QString &url);
    // The one way in. Works out what the text is and sends it down the right
    // path; returns false when it is nothing we can add. Every entry point —
    // drop, command line, clipboard, the Add field — goes through here, so
    // there is one switch rather than one per caller.
    Q_INVOKABLE bool addAnything(const QString &input, const QString &savePath = QString());
    // What addAnything would do with it, as a token for the UI to label:
    // "magnet", "torrentFile", "torrentUrl", "webFile" or "" for nothing.
    Q_INVOKABLE QString inputKind(const QString &input) const;
    // Download a direct http(s) file link (not a .torrent): it appears in the
    // Downloads list like any other download via the HTTP engine decorator.
    Q_INVOKABLE void addHttpUrl(const QString &url, const QString &savePath = QString());
    void setHttpDownloads(HttpDownloadManager *mgr) { m_httpDownloads = mgr; }
    bool altSpeedsActive() const;
    int portStatus() const;
    Q_INVOKABLE void setAltSpeedsActive(bool active);
    Q_INVOKABLE QVariantMap previewTorrent(const QString &filePath) const;
    Q_INVOKABLE void resolvePreview(const QString &infoHash, const QString &name);
    Q_INVOKABLE void addTorrentWithPrefs(const QString &filePath, const QString &savePath,
                                         const QVariantList &priorities);
    // --- the Add download window ---
    // What one pasted line is: {kind, value, hash, name, host, inLibrary, joins}
    // or an empty map for nothing we can add.
    Q_INVOKABLE QVariantMap describeInput(const QString &input) const;
    Q_INVOKABLE bool inLibrary(const QString &infoHash) const;
    // "Show<tab>season" when this episode joins a show already in the library
    Q_INVOKABLE QString seriesMatch(const QString &name) const;
    Q_INVOKABLE void stageMagnet(const QString &uri);          // answers with stagedPreview
    Q_INVOKABLE void discardStaged(const QString &infoHash);
    // the window's choices for one item: folder, files (priority per file, empty = all), start or not
    Q_INVOKABLE void commitStaged(const QString &infoHash, const QString &savePath,
                                  const QVariantList &priorities, bool paused);
    Q_INVOKABLE void addTorrentFileWith(const QString &filePath, const QString &savePath,
                                        const QVariantList &priorities, bool paused);
    Q_INVOKABLE void addMagnetWith(const QString &uri, const QString &savePath, bool paused);
    Q_INVOKABLE void probeUrl(const QString &url);             // answers with urlProbed
    Q_INVOKABLE void fetchTorrentUrl(const QString &url);      // answers with torrentUrlFetched
    // Save folders per kind of download ("game", "video", "other")
    Q_INVOKABLE QString folderFor(const QString &kind) const;
    Q_INVOKABLE void setTypeFolder(const QString &kind, const QString &path);
    Q_INVOKABLE QVariantList typeFolders() const;
    Q_INVOKABLE void copyMagnetLink();
    Q_INVOKABLE void copyInfoHash();
    Q_INVOKABLE void openSaveFolder();
    Q_INVOKABLE bool excludeTorrentFromDefender(int row);   // Windows: exclude this torrent's folder
    Q_INVOKABLE void extractSelected(const QString &password);   // manual extract (empty pw allowed)
    Q_INVOKABLE QString defaultSavePath() const;
    Q_INVOKABLE void setSelectedForceStart(bool on);
    Q_INVOKABLE void setSelectedSuperSeeding(bool on);
    Q_INVOKABLE void markSelectedCompleted();
    Q_INVOKABLE void unmarkSelectedCompleted();
    Q_INVOKABLE void forceRecheckSelected();
    Q_INVOKABLE bool exportSelectedTorrent(const QString &destPath);
    Q_INVOKABLE void forceReannounceSelected();
    Q_INVOKABLE void refreshAll();   // re-announce every torrent + recompute stats
    Q_INVOKABLE void queueUpSelected();
    Q_INVOKABLE void queueDownSelected();
    Q_INVOKABLE void queueTopSelected();
    Q_INVOKABLE void queueBottomSelected();
    Q_INVOKABLE void stopSeedingSelected();
    // Everything selected is a direct download (a link, not a torrent): the
    // menu then hides what only a torrent has, and Pause has nothing to stop
    // once they have all finished.
    Q_INVOKABLE bool selectedOnlyLinks() const;
    Q_INVOKABLE bool selectedOnlyFinishedLinks() const;
    // Ctrl+V on Downloads. A magnet is added right away; a download link or a
    // .torrent on the web comes back for the Add window to show first (a page's
    // address would otherwise download its HTML). Empty when it was handled or
    // there was no link to paste.
    Q_INVOKABLE QString smartPaste();
    // Called when the main window regains focus: if the clipboard holds a magnet
    // link we haven't already surfaced, return it so QML can pop the Add-Magnet
    // dialog pre-filled. Empty string if there's nothing new.
    Q_INVOKABLE QString clipboardMagnetIfNew();
    // The magnet on the clipboard, surfaced before or not: the Add button
    // offers it again after its prompt was cancelled.
    Q_INVOKABLE QString clipboardMagnet() const;

    // Convert a FileDialog url ("file:///C:/x" / "file:///x") to a native local
    // path. QML's naive `replace(/^file:\/\//,"")` left a leading slash before
    // the Windows drive letter ("/C:/x"), breaking every picker on Windows.
    Q_INVOKABLE QString urlToLocalPath(const QString &url) const;

    // per-torrent edits (wrap SessionManager against the current selection)
    Q_INVOKABLE void moveSelectedStorage(const QString &path);
    Q_INVOKABLE void setSelectedDownloadLimit(int kbps);
    Q_INVOKABLE void setSelectedUploadLimit(int kbps);
    Q_INVOKABLE void setSelectedSequential(bool on);
    // false when one of them can't switch now (a player is reading it)
    Q_INVOKABLE bool setSelectedDirect(bool on);
    Q_INVOKABLE bool selectedSequential() const;
    // per-torrent seed rules: stopAfter -1=use default,0=off,1=on; maxSeedDays -1=default,0=unlimited
    Q_INVOKABLE void setSelectedStopAfter(int mode);
    Q_INVOKABLE int  selectedStopAfter() const;
    Q_INVOKABLE void setSelectedMaxSeedDays(int days);
    Q_INVOKABLE int  selectedMaxSeedDays() const;
    Q_INVOKABLE void renameSelected(const QString &name);   // rename the torrent (file 0)
    Q_INVOKABLE QString diagnoseSelectedSlow() const;       // "why is this slow" report
    Q_INVOKABLE void streamSelected();                      // prioritize video + open EXTERNAL player
    Q_INVOKABLE void playSelected();                        // prioritize video + open the embedded player
    // Local-stream URL for a torrent's best video file (preps priorities too);
    // empty if no video / no stream server / metadata not ready.
    Q_INVOKABLE QString streamUrl(int row);
    // Hand off to the OS media player for the exact file being watched.
    Q_INVOKABLE void openExternalForHash(const QString &infoHash, int fileIndex);
    // HUB (movies): the library of watchable video torrents (completed or with
    // enough buffered to start), each with its best video file, cover, download
    // progress and resume/watched position.
    Q_INVOKABLE QVariantList movieLibrary() const { return movieItems(nullptr); }
    // The page a torrent has: {kind: "game"} or {kind: "movie"|"series", title,
    // year, type, tmdbId, poster}; {} when it is neither (nothing to open but the file).
    Q_INVOKABLE QVariantMap torrentPage(const QString &infoHash) const;
    // Open a library item in the embedded player (resolves row from info hash).
    Q_INVOKABLE void playByHash(const QString &infoHash);
    Q_INVOKABLE void playByHashFile(const QString &infoHash, int fileIndex);   // resume a specific episode
    // Next episode's file index after fileIndex (season/episode order), or -1.
    Q_INVOKABLE int nextEpisode(const QString &infoHash, int fileIndex) const;
    // How far the torrent's own video got: {videos, watched, resumeMs, durMs}
    // for its biggest video file (videos > 1 is a pack: no single answer).
    Q_INVOKABLE QVariantMap watchState(const QString &infoHash) const;
    // The inspector with nothing selected: what needs you, what is ready and
    // never opened, and the space left once the downloads land.
    Q_INVOKABLE QVariantMap overview() const;
    // "Keep trying" on a magnet with no file list: say it again in ten more
    // minutes, and keep it out of the Overview until then.
    Q_INVOKABLE void keepTrying(const QString &infoHash);
    Q_INVOKABLE QVariantMap episodeOf(const QString &infoHash, int fileIndex) const;   // {season, episode}, -1 when not an episode
    // Resolved display title for the player header: {title, subtitle, raw}.
    // title/subtitle come from the metadata cache + name parse; raw is the
    // original filename (shown in the info tooltip). fileIndex disambiguates
    // episodes within a season pack.
    Q_INVOKABLE QVariantMap playerTitle(const QString &infoHash, int fileIndex) const;
    // Resolved cover path for a torrent (the show's poster), used by the
    // player's next-episode end card.
    Q_INVOKABLE QString posterForHash(const QString &infoHash) const;
    // The film after this one in its TMDB collection, when the library has it:
    // { infoHash, title, year, poster }. Without it, infoHash is empty and
    // { collectionId, tmdbId } say what to ask TMDB for; both 0 for a film of
    // no collection, or anything that is not a film.
    Q_INVOKABLE QVariantMap nextFilmInLibrary(const QString &infoHash) const;
    // MKV chapters of the playing file → [{startMs, endMs, name, kind}] where
    // kind is "intro"/"credits"/"": drives the player's skip chip. Empty for
    // non-mkv or when the chapters element isn't downloaded yet.
    Q_INVOKABLE QVariantList mkvChapters(const QString &infoHash, int fileIndex) const;
    // Opening/ending times for an anime episode from AniSkip, answered later
    // by skipTimesReady. Only asked for a first season tagged as animation
    // whose MyAnimeList entry matches the show's name.
    Q_INVOKABLE void fetchSkipTimes(const QString &infoHash, int fileIndex);
    // Play a specific video file (episode) of a torrent in the embedded player.
    Q_INVOKABLE void playFile(const QString &infoHash, int fileIndex);
    // playFile's prep (only this file wanted, pieces led by the playback position) without opening
    // a window: the open player loads the next episode itself. "" when refused.
    Q_INVOKABLE QString fileStreamUrl(const QString &infoHash, int fileIndex);
    // Forget a movie's resume position (drops it from HUB "Continue watching").
    Q_INVOKABLE void clearResume(const QString &infoHash, int fileIndex);
    // Player buffer bar + download badge: { totalBytes, downloadedBytes, progress, buffered }.
    // `from` (0..1, the playback position) adds bufferedFrom/bufferedTo: the
    // contiguous run on disk from there, which is what playing on needs.
    Q_INVOKABLE QVariantMap streamFileStats(const QString &infoHash, int fileIndex, double from = -1) const;
    // A track's language (QLocale::Language, as the player reports it) as a
    // two-letter code, matched against the preferred-language lists. "" when
    // the file doesn't say.
    Q_INVOKABLE QString langCode(int qlocaleLanguage) const;
    // Raw video file name (has the quality/audio tags the player badges parse).
    Q_INVOKABLE QString streamFileName(const QString &infoHash, int fileIndex) const;
    Q_INVOKABLE QString streamLocalPath(const QString &infoHash, int fileIndex) const;
    // Watchlist ("My List"): saved titles (not torrents), persisted in QSettings.
    QVariantList watchlist() const;
    Q_INVOKABLE bool inWatchlist(const QString &title, const QString &type) const;
    Q_INVOKABLE void toggleWatchlist(const QVariantMap &item);   // {title,type,poster,year}
    // HUB (games): minimal: list game torrents (cover/progress) and launch them
    // via a user-set executable (no auto-detection yet: improved gradually).
    Q_INVOKABLE QVariantList gameLibrary() const { return gameItems(false); }
    Q_INVOKABLE QString gameExe(const QString &infoHash) const;        // saved exe path, "" if unset
    Q_INVOKABLE QVariantList gameActivity(const QString &infoHash, int days = 14) const;   // secs per day, today last
    // Answers on achievementsReady. The appid comes from the game's files, else
    // the hint (IGDB's), else a Steam store search for the title.
    Q_INVOKABLE void requestAchievements(const QString &infoHash, int steamAppIdHint, const QString &title);
    // The app's record of unlocks, to a file of the user's choosing and back
    // (a backup before formatting). Both take the file dialog's URL.
    Q_INVOKABLE bool exportAchievements(const QString &fileUrl);
    Q_INVOKABLE void importAchievements(const QString &fileUrl);
    Q_INVOKABLE QVariantMap steamArt(int appId) const;   // {hero, logo} on Steam's CDN
    Q_INVOKABLE void setGameExe(const QString &infoHash, const QString &fileUrl);
    // A game whose torrent was removed but which is still installed stays in
    // the library; these tell such a game apart and let the user drop it.
    Q_INVOKABLE bool gameTorrentless(const QString &infoHash) const;
    // What the remove dialog says about the selection: how many, their names,
    // the first one's cover, the bytes on disk and where, who is still being
    // seeded to, and an installed game that outlives its torrent.
    Q_INVOKABLE QVariantMap removalInfo();
    Q_INVOKABLE void forgetGame(const QString &infoHash);
    // A game installed outside its download whose setup files are still in the
    // list: {size, peers} for the game page's card; {} when there is none, or
    // when the person chose to keep them (keepSetupFiles).
    Q_INVOKABLE QVariantMap setupFilesOf(const QString &infoHash) const;
    // The game page's right column (qmlsessionbridge_gamepage.cpp):
    // where the saves are {path, count, lastMs}, and a dated copy of them
    Q_INVOKABLE QVariantMap gameSaves(const QString &infoHash) const;
    Q_INVOKABLE QString backUpSaves(const QString &infoHash, const QString &title);
    Q_INVOKABLE void openPath(const QString &path);
    // the repack's languages and extras {languages, extras: [{name, on}]}
    Q_INVOKABLE QVariantMap gameExtras(const QString &infoHash) const;
    // the Play menu: check the files, launch options, the game's own uninstaller {exe, size}
    Q_INVOKABLE void recheckGame(const QString &infoHash);
    Q_INVOKABLE QString gameLaunchArgs(const QString &infoHash) const;
    Q_INVOKABLE void setGameLaunchArgs(const QString &infoHash, const QString &args);
    Q_INVOKABLE QVariantMap gameUninstaller(const QString &infoHash);
    Q_INVOKABLE bool runUninstaller(const QString &infoHash);
    Q_INVOKABLE void keepSetupFiles(const QString &infoHash);
    Q_INVOKABLE QString gameFolder(const QString &infoHash) const;     // for the picker's start dir
    Q_INVOKABLE void launchGame(const QString &infoHash);              // run saved exe, else open folder
    // Windows: exclude the game's own folder from Defender (UAC prompt), then install.
    Q_INVOKABLE void installGameExcluded(const QString &infoHash);
    // One-click install: extract (if needed) → detect exe → register, or drive the
    // installer (silent where the engine allows, guided otherwise). Drives the
    // card's install-state machine surfaced via gameLibrary()'s "installState".
    Q_INVOKABLE void installGame(const QString &infoHash);
    // Downloads-list surface: the same install/play action on the selected row.
    Q_INVOKABLE bool selectedIsGame() const;
    Q_INVOKABLE int selectedGameState() const;       // GameInstallState, -1 if not a game
    Q_INVOKABLE void installSelectedGame();
    Q_INVOKABLE void playSelectedGame();
    void setStreamPort(quint16 port) { m_streamPort = port; }
    // Whether a player has this torrent open right now (StreamServer::isReading).
    void setStreamReading(std::function<bool(const QString &)> reading) { m_streamReading = std::move(reading); }
    void setMediaGuard(MediaGuard *guard);
    Q_INVOKABLE void setSelectedCategory(const QString &category);
    Q_INVOKABLE void setSelectedTags(const QStringList &tags);
    Q_INVOKABLE void addTrackerToSelected(const QString &url);
    Q_INVOKABLE void removeTrackerFromSelected(const QString &url);
    Q_INVOKABLE void renameSelectedFile(int fileIndex, const QString &newName);
    Q_INVOKABLE void setSelectedFilesPriority(const QVariantList &fileIndices, int priority);
    Q_INVOKABLE int selectedFileCount() const;
    Q_INVOKABLE void copySelectedName();
    Q_INVOKABLE void openSelectedFile();
    Q_INVOKABLE void copySelectedContentPath();
    Q_INVOKABLE QVariantList torrentPalette() const;
    Q_INVOKABLE QVariantList loadSubtitleFile(const QString &path);
    Q_INVOKABLE QString findSidecarSubtitle(const QString &infoHash, int fileIndex);
    // Manual cover/title fix for the selected torrent when the auto match was
    // wrong. typeStr = "movie" | "series" | "game".
    Q_INVOKABLE void relinkSelectedCover(const QString &query, const QString &typeStr);
    Q_INVOKABLE void clearSelectedCover();
    Q_INVOKABLE void importQbittorrent(const QString &savePath);
    // Create a .torrent (mirrors the validated synchronous logic from
    // createtorrentdialog.cpp). Returns "" on success, else an error message.
    // opts keys: source, output, trackers, pieceSize(bytes,0=auto), comment, priv, startSeeding.
    Q_INVOKABLE QString createTorrent(const QVariantMap &opts);
    Q_INVOKABLE QString suggestTorrentOutput(const QString &source) const;

    // Statistics window
    Q_INVOKABLE QVariantMap statistics() const;
    Q_INVOKABLE QVariantMap wrapped(int year) const;   // "Year in Torrents"
    // Diagnostics window (snapshot of listen/DHT/NAT/port reachability)
    Q_INVOKABLE QVariantMap diagnostics() const;
    // Removed-history window
    Q_INVOKABLE QVariantList recentlyRemoved() const;
    Q_INVOKABLE bool restoreRemoved(const QString &hash);
    Q_INVOKABLE void clearRemovedHistory();
    // Generic clipboard copy (inspector full hash, etc.)
    Q_INVOKABLE void copyToClipboard(const QString &text);

    // selection-state + global lists for the context menu
    Q_INVOKABLE int selectedDownloadLimit() const;
    Q_INVOKABLE int selectedUploadLimit() const;
    Q_INVOKABLE QString selectedCategory() const;
    Q_INVOKABLE QStringList selectedTagList() const;
    Q_INVOKABLE QStringList categories() const;

    QString selectedName() const;
    QString selectedSize() const;
    QString selectedHash() const;
    QString selectedInfoHash() const;
    QString selectedCopyKind() const;
    QString selectedDownloaded() const;
    QString selectedDownSpeed() const;
    QString selectedUpSpeed() const;
    int selectedDownRate() const;
    int selectedUpRate() const;
    QString selectedEta() const;
    int selectedSeeds() const;
    int selectedPeers() const;
    QString selectedRatio() const;
    double selectedProgress() const;
    QString selectedUploaded() const;
    QString selectedAvailability() const;
    QString selectedAdded() const;
    QString selectedPath() const;
    QString selectedState() const;
    QString selectedStateKey() const;
    bool selectedFilesMissing() const;
    QString selectedPoster() const;
    QString selectedDescription() const;
    QString selectedMetaTitle() const;
    QString selectedMetaInfo() const;
    bool selectedForceStart() const;
    bool selectedSuperSeeding() const;
    bool selectedCompleted() const;
    bool selectedDataDone() const;
    bool selectedDirect() const;
    bool selectedPaused() const;
    bool selectedHasArchives() const;
    bool selectedHasVideo() const;
    QVariantList selectedPeerList() const;
    bool peersLoading() const { return m_peersLoading; }
    QVariantList selectedFiles() const;
    QVariantList selectedTrackers() const;
    QVariantMap selectedPieces() const;
    bool hasSelection() const;
    bool bulkRemoveInProgress() const { return m_bulkRemoveInProgress; }

    // The Peers detail tab is expensive (pulls every peer from libtorrent), so the
    // peer list only refreshes per tick while that tab is actually open.
    Q_INVOKABLE void setDetailPeersActive(bool active);

    void emitStats();

    // Post-download action: run the user's chosen action (close app / lock /
    // sleep / hibernate / sign out / shut down / restart: see the
    // "postDownloadAction" setting) after all downloads complete. The QML side
    // shows a cancelable countdown, then calls this.
    Q_INVOKABLE void performPostDownloadAction();

    // Get & Watch: after a release is added, watch its hash and auto-open the
    // player once it's buffered enough. cancelWatch drops a pending request.
    // target: {fileIdx, fileName, season, episode}, which file of a pack to play.
    Q_INVOKABLE void watchWhenReady(const QString &infoHash, const QString &title,
                                    const QVariantMap &target = QVariantMap());
    // One episode out of a pack: once the file list is known, download only it.
    Q_INVOKABLE void pickFileWhenReady(const QString &infoHash, const QVariantMap &target);
    Q_INVOKABLE void cancelWatch(const QString &infoHash);
    // Give up on this release for another: stop waiting and drop what it fetched (to the Trash).
    Q_INVOKABLE void abandonWatch(const QString &infoHash);
    // Get & Install: same idea for games; download → install chain → launch.
    Q_INVOKABLE void installWhenReady(const QString &infoHash, const QString &title);
    Q_INVOKABLE void cancelInstall(const QString &infoHash);

signals:
    void stagedPreview(const QString &infoHash, const QVariantMap &preview);
    void urlProbed(const QString &url, const QVariantMap &info);
    void torrentUrlFetched(const QString &url, const QString &localPath);   // empty path: failed
    void typeFoldersChanged();
    void statsChanged();
    void watchlistChanged();
    void selectionChanged();
    void bulkRemoveInProgressChanged();
    // Heavy per-selection lists (peers/files/trackers/pieces) notify on this
    // instead of selectionChanged, which fires every ~1s from emitStats() and
    // would otherwise rebuild those big lists every second.
    void selectionListsChanged();
    void historyChanged();
    void queueRefreshNeeded();
    void queueMoved(int from, int to);
    void previewPosterReady(const QString &infoHash, const QString &posterPath);
    void allDownloadsComplete();   // fired once when the last active download finishes
    void toast(const QString &title, const QString &body);   // in-app toast (stream feedback, etc.)
    void openPlayer(const QString &url, const QString &title, const QString &infoHash, int fileIndex);
    void watchBuffering(const QString &title);   // Get&Watch: added, downloading until playable
    void watchProgress(const QString &infoHash, double percent);   // 0..1, each tick while pending
    void watchFailed(const QString &title);      // Get&Watch: gave up (no seeds / no metadata)
    void watchHealth(const QString &infoHash, int downBps, int peers, int waitedSec);   // each tick while pending
    // Everything the player's waiting screen says, each tick while pending:
    // {meta, have, need, down, peers, seeds, elapsed, noSource}. have/need are
    // the bytes needed to start playing smoothly, not the file. noSource: no
    // peer for 45 s, the wait is over (the download stays in the list).
    void waitState(const QString &infoHash, const QVariantMap &state);
    void skipTimesReady(const QString &infoHash, int fileIndex, const QVariantList &chapters);
    void mediaQuarantined(const QString &infoHash, const QString &fileName,
                          const QString &kindKey, const QString &searchQuery);
    void mediaLure(const QString &infoHash, const QString &fileName, const QString &searchQuery);
    void gamesChanged();   // a game started/stopped → refresh the game library
    void achievementsReady(const QString &infoHash, int steamAppId, const QVariantList &achievements,
                           int unlocked, int total);
    // Raised while the game runs, one per achievement, as the emulator writes it.
    void achievementUnlocked(const QString &gameTitle, const QString &name, const QString &icon,
                             const QString &percentLabel, bool rare,
                             const QString &description, int unlocked, int total);
    // Something stuck that only the person can fix, once per item and reason:
    // {infoHash, reason ("fetching" | "nospace" | "missing"), title, poster,
    //  minutes, need, disk, diskPath, diskFree}
    void needsYou(const QVariantMap &notice);
    void movieReady(const QString &infoHash, const QString &name);   // a movie/series finished → offer Play now
    void gameReady(const QString &infoHash, const QString &name);    // game download done → offer Install
    void installProgress(const QString &infoHash, double percent);  // Get&Install download/install progress
    void installFailed(const QString &title, const QString &reasonKey); // gi_failed / gi_need_setup
    // An installer that runs on its own and no folder chosen for games yet:
    // the UI asks once, saves it as gameInstallDir, and calls installGame again.
    void installFolderNeeded(const QString &infoHash);
    void installFinished(const QString &infoHash, const QString &title); // launched (or ready)
    // A .torrent arrived from outside the UI (file association, CLI, second
    // instance). QML routes it through the same add dialog as a drag-drop so
    // the user always picks save path / files: never a silent auto-download.
    void openTorrentRequested(const QString &path);
    void altSpeedsActiveChanged();
    void portStatusChanged();

private slots:
    void sampleSpeeds();
    void onWatchTick();   // poll pending Get&Watch hashes; open the player when buffered
    void pollPendingWatch(bool verbose);
    int bestVideoFile(int row) const;          // the largest video file, or -1
    int videoToPlay(int row) const;            // the one to go on with, see EpisodeGroup::fileToContinue
    // The file a pending watch plays: its target's episode, else the largest video.
    int watchFile(int row, const QString &infoHash);
    void pollPendingFilePick();   // pickFileWhenReady: set priorities once metadata is in
    void prepStream(int row, int fileIndex);   // resume, only this file, head + tail first
    void onExtractionCompleted(const QString &infoHash, bool success);  // chain → detect/install
    void onExtractionProgress(const QString &infoHash, int percent);
    void onGameTorrentFinished(const QString &name, const QString &infoHash);  // auto-install hook

private:
    void noteIfNeverOpened(int row);
    // "S01E02", or "Ep 353" for a fansub's absolute number ("[Group] Show - 353"),
    // which the parser reads as season 1. Empty when the file has no episode.
    static QString episodeCode(const QString &fileName, int season, int episode, bool *absolute = nullptr);
    // States surfaced to the game card as "installState" (int). Values MUST match
    // GameInstall::* (services/integrations/gameinstall.h); QML and tests depend on them.
    enum GameInstallState {
        GIS_Downloading    = GameInstall::Downloading,
        GIS_ReadyToInstall = GameInstall::ReadyToInstall,
        GIS_Extracting     = GameInstall::Extracting,
        GIS_Installing     = GameInstall::Installing,
        GIS_Ready          = GameInstall::Ready,
        GIS_Playing        = GameInstall::Playing,
        GIS_NeedsSetup     = GameInstall::NeedsSetup,
        GIS_Failed         = GameInstall::Failed,
    };
    int gameInstallState(const QString &infoHash, bool completed) const;
    bool isGameTorrent(int row) const;               // game detection (metadata → parser → exe/no-video)
    void finalizeInstall(const QString &infoHash);   // post-extract: detect exe or run installer
    void runInstaller(const QString &infoHash, const QString &installerExe, const QString &folder);
    // Starts following a running game: playtime, "playing now", achievements.
    void followRunningGame(const QString &hash, qint64 pid, const QString &exe, qint64 nowMs);
    // Games started without us (an installer's "launch" box, a shortcut).
    void noticeOutsideLaunches(qint64 nowMs);
    void pollInstallWatch();   // guided installs: watch the folder for a produced exe
    // The game's exe in the folder Windows lists it installed in, "" if none.
    QString installedGameExe(const QString &infoHash, qint64 sinceMs) const;
    QString silentInstallDir(const QString &infoHash) const;
    bool gameOutlivesTorrent(const QString &infoHash) const;
    QString readyNote(const QString &infoHash, const QString &exe) const;   // the "ready" toast's body
    void measureSilentInstalls();
    void pollPendingInstall(); // Get & Install: download → installGame → launch

    IEngine *m_session;   // the session API: SessionManager in-process today, IpcEngine after the split
    HttpDownloadManager *m_httpDownloads = nullptr;   // direct-HTTP downloads (set in main.cpp)
    MediaGuard *m_guard = nullptr;
    bool guardRefuses(const QString &infoHash, int fileIndex);
    QString searchQueryFor(const QString &infoHash) const;
    QHash<QString, QPair<QString, qint64>> m_pendingWatch;   // infoHash → {title, startedAtSec}
    QSet<QString> m_watchPrepped;   // pending watches whose file is already being fetched for playback
    QHash<QString, qint64> m_watchNoPeersSince;   // infoHash → first second seen with no peer
    QHash<QString, QElapsedTimer> m_watchClock;   // since watchWhenReady, for the start-up timings in the log
    QTimer m_watchFast;   // a quicker look than the engine's ~1 s tick while something waits to play
    QHash<QString, QVariantMap> m_watchTargets;   // infoHash → the file to play, see watchWhenReady
    QHash<QString, QPair<QVariantMap, qint64>> m_pendingFilePick;   // infoHash → {target, startedAtSec}
    QHash<QString, QSet<int>> m_pickedFiles;   // episodes picked out of one pack, all kept wanted
    QNetworkAccessManager *m_probeNet = nullptr;  // the Add window's link probes
    AddOptions addOptions(const QString &savePath, const QVariantList &priorities, bool paused);
    QVariantMap buildPreview(const QString &name, const QString &infoHash,
                             const QStringList &paths, const QList<qint64> &sizes) const;
    void onStagedMetadata(const QString &hash, const QString &name, qint64 totalSize,
                          const QStringList &paths, const QList<qint64> &sizes);
    QNetworkAccessManager *m_skipNet = nullptr;   // AniSkip and the AniList lookup before it
    QHash<QString, QPair<QString, qint64>> m_pendingInstall; // Get&Install: infoHash → {title, startedAtSec}
    QSet<QString> m_installStarted;   // hashes where installGame was already kicked for pending install
    QHash<QString, qint64> m_runningGames;   // infoHash → pid of a launched (detached) game
    QHash<QString, qint64> m_gameStartMs;    // infoHash → launch timestamp (ms)
    QHash<QString, QString> m_runningExe;    // infoHash → the exe launched, for the early-exit notice
    QHash<QString, quintptr> m_runningHandle; // infoHash → handle held to read the exit code (Windows)
    bool m_runningRestored = false;          // games still running from before this start, picked up once
    qint64 m_runningSavedMs = 0;             // last "seen alive" write to settings
    qint64 m_outsideScanMs = 0;              // last look for games started outside the app
    SeenProcesses m_seenProcesses;           // the ones that look already ruled out
    void persistRunningGame(const QString &hash, qint64 nowMs);
    void restoreRunningGames();
    QHash<QString, int> m_gameInstallState;  // infoHash → transient GameInstallState overlay
    QHash<QString, qint64> m_installWatch;   // infoHash → pid of a guided installer being watched
    QHash<QString, qint64> m_installSince;   // infoHash → ms the guided installer was opened
    QHash<QString, QString> m_installImage;  // infoHash → installer exe name, any copy of which still running means not done
    QHash<QString, QString> m_installTarget; // infoHash → folder an unattended install was sent to
    QSet<QString> m_extracted;               // infoHashes already extracted (avoid re-extracting)
    QHash<QString, int> m_extractProgress;   // infoHash → 0-100 while its archives unpack
    QHash<QString, int> m_installProgress;   // infoHash → 0-99 while a silent install fills its folder
    QHash<QString, qint64> m_installExpect;  // infoHash → bytes the installer's own files add up to
    qint64 m_installMeasuredMs = 0;          // last time the silent installs' folders were sized
    bool m_installMeasuring = false;         // a sizing pass is running off the GUI thread
    void pollRunningGames();   // detect game exit → record playtime
    void importLegacyPlaytime();
    std::unique_ptr<PlayLog> m_playLog;
    std::unique_ptr<AchievementLedger> m_achLedger;   // before the service, which points at it
    std::unique_ptr<AchievementService> m_achievements;
    std::unique_ptr<AchievementWatch> m_achWatch;
    QHash<QString, int> m_achAppId;            // infoHash → the appid its lookups resolved to
    QHash<QString, QString> m_achTitle;        // infoHash → the title to name in the notice
    QHash<QString, QStringList> m_achAnnounce; // infoHash → unlocks waiting for their names
    QString achievementDir(const QString &infoHash) const;
    QString saveFolderOf(const QString &infoHash) const;
    QHash<QString, QVariantMap> m_uninstallCache;   // infoHash → gameUninstaller(), walked once
    // resumeItems(): the last list, rebuilt outside any binding (see the getter)
    void rebuildResumeItems();
    // The libraries, or only what the resume list can show: it is rebuilt while
    // a film plays, and asking for every torrent's files held the window.
    QVariantList movieItems(const QSet<QString> *only) const;
    QVariantList gameItems(bool playedOnly) const;
    int videoToPlay(const QString &infoHash, const std::vector<FileInfo> &files,
                    const ResumeRecords &saved) const;
    bool m_filmPlaying = false;
    mutable QVariantList m_resumeItems;
    mutable qint64 m_resumeBuiltAt = 0;
    mutable bool m_resumeQueued = false;
    // selectedHasVideo / selectedSequential / selectedForceStart /
    // selectedSuperSeeding / selectedIsGame: what the engine says of the
    // selected torrent, asked for outside any binding. In split mode the
    // question is a call that runs the event loop, and asked from a binding a
    // tick arriving meanwhile re-ran it (QML: binding loop on the detail
    // panel's Mark button and the menu's Sequential tick). Kept per torrent,
    // asked again when a few seconds old (metadata can bring the video).
    struct EngineFlags { bool playable = false; bool sequential = false; bool forceStart = false;
                         bool superSeeding = false; bool isGame = false; qint64 at = 0; };
    mutable QHash<QString, EngineFlags> m_engineFlags;
    mutable QSet<QString> m_engineFlagsQueued;
    const EngineFlags *selectedEngineFlags() const;
    void fetchEngineFlags(const QString &hash);
    void onAchievementsLookedUp(const QString &key, int appId, const QVariantList &list);
    void startAchievementWatch(const QString &infoHash);
    void stopAchievementWatch(const QString &infoHash);
    MetadataResolver *m_resolver;
    quint16 m_streamPort = 0;
    int m_selectedIndex = -1;
    QList<int> m_selectedRows;
    QString m_lastClipboardMagnet;   // dedupe: don't re-prompt for the same clipboard content
    bool m_bulkRemoveInProgress = false;
    static QString normalizeClipboardMagnet(const QString &clip);
    GeoIpResolver *m_geoIp = nullptr;
    QTimer m_peerListThrottle;      // coalesce geo-lookup results into ≤1 peer-list rebuild/sec
    bool m_detailPeersActive = false;   // true only while the Peers detail tab is open
    bool m_peersLoading = false;        // first peer build pending (show placeholder)
    QVariantList m_peerCache;           // built off the click / per tick, not on the QML binding path
    void rebuildPeerCache();            // heavy peersAt build → cache (deferred, never on the click)
    bool m_shutdownArmed = false;   // debounce so the countdown fires once per drain
    QTimer *m_streamTimer = nullptr;   // polls until a streamed file is buffered
    QString m_streamFilePath;
    std::function<bool(const QString &)> m_streamReading;
    int m_streamIndex = -1;
    int m_streamFileIdx = -1;
    int m_streamTries = 0;          // stop polling for buffer after a while (dead torrent)

    QTimer m_sampleTimer;
    QVector<int> m_downloadHistory;
    QVector<int> m_uploadHistory;
    QHash<QString, qint64> m_pausedSince;   // hash -> unix secs it stopped (Free up space)
    bool m_stillLoaded = false;
    bool m_incomingSeen = false;   // someone connected in: the port is reachable
    int m_reachTick = 0;
    QSet<QString> m_needsSeen;
    QHash<QString, qint64> m_fetchSnooze;   // infoHash → fetchingSecs at which it is news again
    bool fetchingTooLong(const QString &infoHash, qint64 fetchingSecs) const
    { return fetchingSecs >= qMax<qint64>(600, m_fetchSnooze.value(infoHash, 0)); }
    // The name a torrent is shown by (its resolved title, else its parsed
    // name) and, through poster, its cover as a file URL when there is one.
    QString shownTitle(const QString &infoHash, const QString &rawName, QString *poster = nullptr) const;     // "hash/reason" already raised
    void watchNeeds();
    void trackStillSince();
    QHash<QString, QVector<int>> m_torrentDownHist;   // per-torrent rate rings (by hash)
    QHash<QString, QVector<int>> m_torrentUpHist;

    // Counts/totals recomputed in one pass per stats tick (recomputeAggregates)
    // so the seven count/speed getters don't each re-loop the whole library on
    // every QML read (~10 O(torrents) passes/sec → 1).
    void recomputeAggregates();
    int m_activeCount = 0, m_downloadingCount = 0, m_seedingCount = 0,
        m_pausedCount = 0, m_completedCount = 0, m_queuedCount = 0, m_problemCount = 0;
    int m_totalDownRate = 0, m_totalUpRate = 0;
    bool m_anyDownloading = false;
    static constexpr int HistoryMaxPoints = 60;
};

#endif // QMLSESSIONBRIDGE_H
