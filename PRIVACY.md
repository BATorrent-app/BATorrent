# Privacy Policy

**Last updated:** December 30, 2026

## Summary

BATorrent has **no telemetry, no analytics, no ads and no user accounts**, and it never sells or shares your data. It makes a small number of network connections to do its job (listed below), none of them to profile you. The official builds also send a crash report when the app crashes; see [Crash reports](#crash-reports). Everything else stays on your machine.

## What the app does NOT do

- No telemetry
- No analytics
- No usage tracking
- No advertising
- No user accounts
- No selling or sharing of your data for advertising/tracking

## Network connections the app makes

BATorrent only connects to the network to perform a feature you're using. Most are optional and can be turned off:

| Connection | Purpose | When | Can be disabled? |
|---|---|---|---|
| BitTorrent peers | Download/upload torrent data | When you add a torrent | Remove the torrent |
| Tracker announces | Find peers for your torrents | When a torrent is active | Remove trackers |
| DHT network | Decentralized peer discovery | When DHT is enabled | Settings → Network → uncheck DHT |
| Search sources and add-ons (some are on from the start) | Find releases: they get the title or its IMDb number | When you search, or open a title's page | Settings → Add-ons |
| Public trackers, for a game's page | Count who is sharing each release listed: they get the releases' hashes | When you open a game's page or install one from it | Don't open a game's page |
| fitgirl-repacks.site | Find the group's own release of a game: it gets the game's title | When you open a game's page or install one from it | Don't open a game's page |
| Cinemeta (Stremio) | Episode numbers and dates of a series | When you open a series' page | Don't open a series' page |
| The Movie Database (TMDB) | Movie/series titles, posters and details | When you use Discover or title search, and when a film or series is added, for its poster | No setting yet |
| IGDB | Game titles, covers and details | When you use game discovery/search, and when a game is added, for its cover | No setting yet |
| Steam | A game's art, and the names and icons of its achievements | When a game is in your library, or you open its page | No setting yet |
| OpenSubtitles, SubDL, Gestdown | Find a subtitle: they get the title, season and episode | When you look for one, or a video has none in your language | Settings → uncheck "Download subtitles automatically" |
| AniList and AniSkip | When an anime's opening and ending start: they get its title and episode number | When you play an animated series | No setting yet |
| ipinfo.io | Resolve a peer's country flag in the Peers tab | Only while the Peers tab is open | Don't open the Peers tab |
| db-ip.com | Download a country list, looked up on your machine to prefer nearby peers | Once, on the first start | No setting yet |
| Game catalogs (one comes with the app, on GitHub; you can add others) | Download the list searched for games | When the app loads its catalogs | Remove the catalog in Settings |
| Public tracker list (GitHub) | Download a list of trackers added to new torrents | On startup | No setting yet; "Add public trackers automatically to new torrents" only decides whether it is used |
| iblocklist.com | Download a list of known bad peers | Only if "Block known bad peers" is on (off by default) | Settings → uncheck "Block known bad peers" |
| Real-Debrid, TorBox | Fetch a torrent through your own account there: they get its magnet | Only if you add your key | Remove the key in Settings |
| Your VPN's server | Carry the torrents' traffic | Only if you import a profile and connect | Disconnect in Settings → VPN |
| GitHub API | Check for app updates | On startup (silent) | Settings → Update source → Disabled |
| Gitee API | Check for app updates (China mirror) | Only if selected | Settings → Update source |
| Plex / Jellyfin | Send finished media to your own server | Only if you configure a server | Don't configure a media server |
| Telegram API | Send notifications you configured | Only if a bot token is set | Remove the bot token in Settings |
| api.ipify.org | IP-leak test in Diagnostics | Only when you click "Test outgoing IP" | Don't click the button |
| Discord | Show "now playing/downloading" rich presence | Only if Discord is running and the option is on | Settings → uncheck Discord presence |
| WebUI (localhost) | Remote control from your browser | Only if WebUI is enabled | Settings → WebUI → uncheck |
| Sentry | Crash report | Only after the app crashes | No setting yet; see below |

These services receive only what the request needs, for example a title you searched for, or a peer's IP address to look up its country. They get no account, identity or usage data, because the app collects none.

## Crash reports

The builds on the GitHub releases page (Windows, macOS and Linux, including the
winget and Homebrew packages that use them) include [Sentry](https://sentry.io)
crash reporting. The Microsoft Store build does not.

- A report is sent only when the app or its engine process crashes. Nothing is
  sent while it runs normally.
- The report contains the crash stack (a minidump of the crashed process), the
  operating system and CPU type, and the BATorrent and libtorrent versions. A
  minidump is a snapshot of part of the process memory, so it can contain bits of
  whatever the app was handling at that moment, such as a file or torrent name.
- Logs, settings and your torrent list are not attached.
- Like any server, Sentry sees the IP address the report comes from.
- There is no switch to turn it off in the app yet. Builds you compile yourself
  don't include it unless you set `BAT_SENTRY_DSN`.
- Reports are used only to find and fix crashes.

The app also writes its own crash notes to `<AppData>/BATorrent/crashes/`. Those
stay on your machine; after a crash the app may offer to open a pre-filled GitHub
issue, and nothing is sent unless you submit it.

## Data stored locally

All data is stored on your machine only:

- **Settings:** `QSettings` (Registry on Windows, plist on macOS, config file on Linux)
- **Resume data:** `<AppData>/BATorrent/resume/`, torrent state for restart recovery
- **Logs:** `<AppData>/BATorrent/logs/`, local log files, never transmitted
- **Crash data:** `<AppData>/BATorrent/crashes/` and the Sentry queue in `<AppData>/BATorrent/sentry-*`
- **Credentials:** Telegram bot token, WebUI password, and media-server keys stored via the OS keychain (macOS Keychain, Windows DPAPI) when available, or QSettings otherwise

## Open source

BATorrent is open source under the MIT license. The full source code is available at [github.com/Mateuscruz19/BATorrent](https://github.com/Mateuscruz19/BATorrent) for audit.

## Contact

For privacy questions: [GitHub Issues](https://github.com/Mateuscruz19/BATorrent/issues) or Discord ([Mateus Cruz](https://discord.com/users/241995362057977856)).
