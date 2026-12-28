# =============================================================================
#  BATorrent Test Suite
#  Framework: Catch2 v3
#  Tools:     ASan, MSVC /analyze, CppCheck, CRT Debug Heap, Dr. Memory
# =============================================================================
enable_testing()

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Svg Test Multimedia)
# In fork mode the tests must exercise the SAME vendored engine the app ships
# (BAT_TORRENT_LIB set by the root CMakeLists), not the system libtorrent.
if(NOT BAT_LIBTORRENT_SOURCE)
    find_package(LibtorrentRasterbar REQUIRED)
endif()

# --- Fetch Catch2 v3 ---
include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(CTest)
include(Catch)

# --- Common sources (everything except main.cpp) ---
set(COMMON_SOURCES
    ${CMAKE_SOURCE_DIR}/src/torrent/iengine.h        # header-only QObject — listed so AUTOMOC builds its metaobject
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/addkind.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/filetree.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_query.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_streaming.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_config.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_limits.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_apply.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionconfig.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionresume.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_persistence.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_categories.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_pertorrent.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_alerts.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_alerts_finish.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_info.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_network.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_security.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_lifecycle.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_staging.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_route.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_tick.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_stats.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_import.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/sessionmanager_extract.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/contentprobe.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/ipblocklist.cpp
    ${CMAKE_SOURCE_DIR}/src/torrent/proxycontroller.cpp
    ${CMAKE_SOURCE_DIR}/src/services/security/crashhandler.cpp     # CrashHandler::lastReport (used by qmlposterbridge)
    ${CMAKE_SOURCE_DIR}/src/services/platform/translator.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/statshistory.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/soundplayer.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/soundsynth.cpp
    ${CMAKE_SOURCE_DIR}/src/services/subtitles/subtitleparser.cpp
    ${CMAKE_SOURCE_DIR}/src/services/subtitles/asstext.cpp
    ${CMAKE_SOURCE_DIR}/src/services/subtitles/subtitlesearch.cpp
    ${CMAKE_SOURCE_DIR}/src/services/security/suspiciousscan.cpp
    ${CMAKE_SOURCE_DIR}/src/services/security/mediasniff.cpp
    ${CMAKE_SOURCE_DIR}/src/services/security/mediaguard.cpp
    ${CMAKE_SOURCE_DIR}/src/ipc/mediaframe.cpp
    ${CMAKE_SOURCE_DIR}/src/ipc/mediahost.cpp
    ${CMAKE_SOURCE_DIR}/src/ipc/sharedsegment.cpp
    ${CMAKE_SOURCE_DIR}/src/ipc/mediasandbox.cpp
    ${CMAKE_SOURCE_DIR}/src/ipc/remotesource.cpp
    ${CMAKE_SOURCE_DIR}/src/ipc/mediafeed.cpp
    ${CMAKE_SOURCE_DIR}/src/ipc/mediachannel.cpp
    ${CMAKE_SOURCE_DIR}/src/ipc/playerprogram.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/isolatedmediaplayer.cpp
    ${CMAKE_SOURCE_DIR}/src/services/security/archivescan.cpp
    ${CMAKE_SOURCE_DIR}/src/services/security/archiveextractor.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/releasepick.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/gamereleasepick.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/searchranker.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/releasetrust.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/debridpick.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/installerprofile.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/trackerscrape.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/gameinstall.cpp
    ${CMAKE_SOURCE_DIR}/src/services/games/playlog.cpp
    ${CMAKE_SOURCE_DIR}/src/services/games/achievements.cpp
    ${CMAKE_SOURCE_DIR}/src/services/games/achievementformats.cpp
    ${CMAKE_SOURCE_DIR}/src/services/games/achievementfiles.cpp
    ${CMAKE_SOURCE_DIR}/src/services/games/achievementledger.cpp
    ${CMAKE_SOURCE_DIR}/src/services/games/achievementservice.cpp
    ${CMAKE_SOURCE_DIR}/src/services/games/achievementwatch.cpp
    ${CMAKE_SOURCE_DIR}/src/services/games/steamstore.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/gameexedetect.cpp
    ${CMAKE_SOURCE_DIR}/src/services/security/defender.cpp
    ${CMAKE_SOURCE_DIR}/src/webui/webserver.cpp
    ${CMAKE_SOURCE_DIR}/src/webui/streamserver.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/rssmanager.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/addonmanager.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/deadreleases.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/addonparse.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/cinemeta.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/addonfinish.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/addoncatalog.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/updater.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/logger.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/appendfile.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/audiomode.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/episodegroup.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/filegroups.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/nameparser.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/releasegroup.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/contentlanguage.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/settingsbackup.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/settingspolicy.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/fileassociation.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/autostart.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/mkvchapters.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/aniskip.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/gamesourcemanager.cpp
    ${CMAKE_SOURCE_DIR}/src/services/downloads/httpdownload.cpp
    ${CMAKE_SOURCE_DIR}/src/services/downloads/httpdownloadmanager.cpp
    ${CMAKE_SOURCE_DIR}/src/services/downloads/httpmergeengine.cpp
    ${CMAKE_SOURCE_DIR}/src/app/vpnwiring.cpp
    ${CMAKE_SOURCE_DIR}/src/app/alttap.cpp
    ${CMAKE_SOURCE_DIR}/src/app/waitingfetch.cpp
    ${CMAKE_SOURCE_DIR}/src/app/boothealth.cpp
    ${CMAKE_SOURCE_DIR}/src/services/vpn/wgtunnel.h
    ${CMAKE_SOURCE_DIR}/src/services/vpn/vpnmanager.h
    ${CMAKE_SOURCE_DIR}/src/services/vpn/vpnmanager.cpp
    ${CMAKE_SOURCE_DIR}/src/services/vpn/legacytunnels.cpp
    # C++<->QML bridge layer (split per domain) + its backend deps (for test_bridge)
    ${CMAKE_SOURCE_DIR}/src/bridges/qmlpostermodel.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/librarygroups.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmllibrarymodel.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_add.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_addwindow.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_freeup.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_gamepage.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_details.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_create.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_games.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_gameinstall.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_achievements.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_library.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_playback.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_overview.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_guard.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_subtitles.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_watch.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_selection.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_disk.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_transfers.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_actions.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_diagnose.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_queue.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_clipboard.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/session/qmlsessionbridge_stats.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmlthemebridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_util.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_attrs.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_work.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_addons.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_next.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_covers.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_activate.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_ranking.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_getwatch.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_aggregate.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/search/qmlsearchbridge_games.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmlsettingsbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmlrssbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmladdonbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmlpairingbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmlsubtitlebridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmllogbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmlnotificationbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/discordrpcbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmlupdaterbridge.cpp
    ${CMAKE_SOURCE_DIR}/src/bridges/qmli18nbridge.h   # header-only QObject
    ${CMAKE_SOURCE_DIR}/src/services/metadata/metadataresolver.cpp
    ${CMAKE_SOURCE_DIR}/src/services/metadata/metadatamatch.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/discoveryservice.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/discoveryservice_title.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/discoveryservice_game.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/discoveryservice_art.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/logotone.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/discoveryassemble.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/discoverysearch.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/discoveryfinish.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/hublogic.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/tmdbparse.cpp
    ${CMAKE_SOURCE_DIR}/src/services/discovery/igdbparse.cpp
    ${CMAKE_SOURCE_DIR}/src/services/platform/qrcodegen.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/geoip.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/geoipdb.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/geoipprovider.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/discordrpc.cpp
    ${CMAKE_SOURCE_DIR}/src/services/integrations/notifier.cpp
    ${CMAKE_SOURCE_DIR}/src/services/security/passwordhash.cpp
    ${CMAKE_SOURCE_DIR}/src/services/security/secretstore.cpp
)

find_package(ZLIB REQUIRED)
set(COMMON_LIBS
    Qt6::Widgets Qt6::Network Qt6::Svg Qt6::Test Qt6::Multimedia
    ${BAT_TORRENT_LIB}
    Catch2::Catch2WithMain
    ZLIB::ZLIB
)
if(WIN32)
    list(APPEND COMMON_LIBS shell32 ole32 userenv version)   # shell ops via the bridge deps; AppContainer
    list(APPEND COMMON_LIBS dwmapi psapi dbghelp iphlpapi)   # the rest of the app's Win32 set
    list(APPEND COMMON_SOURCES ${CMAKE_SOURCE_DIR}/src/ipc/appcontainer_win.cpp)
endif()

set(COMMON_DEFS APP_VERSION="test")
if(WIN32)
    # NOMINMAX as in the app: windows.h's max() macro breaks libtorrent's aux::max.
    list(APPEND COMMON_DEFS _WIN32_WINNT=0x0601 NOMINMAX)
endif()

# =============================================================================
#  OPTIONS
# =============================================================================
option(BAT_ASAN       "Enable AddressSanitizer"              OFF)
option(BAT_CPPCHECK   "Enable CppCheck static analysis"      OFF)
option(BAT_MSVC_ANALYZE "Enable MSVC /analyze"               OFF)
option(BAT_CRT_DEBUG  "Enable Windows CRT Debug Heap"        OFF)
option(BAT_DRMEMORY   "Add Dr. Memory wrapper targets"       OFF)

# =============================================================================
#  TOOL: AddressSanitizer (ASan)
# =============================================================================
if(BAT_ASAN)
    if(MSVC)
        add_compile_options(/fsanitize=address)
        # MSVC ASan doesn't need a link flag, but incompatible with /RTC
        string(REGEX REPLACE "/RTC[^ ]*" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
        string(REGEX REPLACE "/RTC[^ ]*" "" CMAKE_C_FLAGS_DEBUG   "${CMAKE_C_FLAGS_DEBUG}")
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=address)
    endif()
    message(STATUS "[BAT] AddressSanitizer ENABLED")
endif()

# =============================================================================
#  TOOL: MSVC Code Analysis (/analyze)
# =============================================================================
if(BAT_MSVC_ANALYZE AND MSVC)
    add_compile_options(/analyze /analyze:external- /W4)
    message(STATUS "[BAT] MSVC /analyze ENABLED")
endif()

# =============================================================================
#  TOOL: CppCheck
# =============================================================================
if(BAT_CPPCHECK)
    find_program(CPPCHECK_EXE cppcheck)
    if(CPPCHECK_EXE)
        set(CMAKE_CXX_CPPCHECK
            ${CPPCHECK_EXE}
            --enable=warning,performance,portability
            --suppress=missingIncludeSystem
            --inline-suppr
            --quiet
        )
        message(STATUS "[BAT] CppCheck ENABLED: ${CPPCHECK_EXE}")
    else()
        message(WARNING "[BAT] CppCheck requested but not found in PATH")
    endif()
endif()

# =============================================================================
#  TOOL: Windows CRT Debug Heap
# =============================================================================
if(BAT_CRT_DEBUG AND WIN32)
    list(APPEND COMMON_DEFS BAT_CRT_DEBUG_HEAP)
    message(STATUS "[BAT] CRT Debug Heap ENABLED")
endif()

# =============================================================================
#  Helper: create a test target
# =============================================================================
# The app sources every test links are compiled ONCE here instead of once per
# test target: with 40+ targets that was the same ~107 translation units built
# over and over, and it dominated the CI test job.
#
# OBJECT, not STATIC: a static archive lets the linker drop translation units
# nothing references directly, which would silently take Qt metatype/static
# registrations with it. OBJECT keeps the link contents identical to before.
add_library(bat_test_core OBJECT ${COMMON_SOURCES})
target_compile_definitions(bat_test_core PUBLIC ${COMMON_DEFS})
target_link_libraries(bat_test_core PUBLIC ${COMMON_LIBS})
target_include_directories(bat_test_core PUBLIC ${CMAKE_SOURCE_DIR}/src)

function(bat_add_test NAME SOURCE)
    # Qt MOC needs AUTOMOC
    set(CMAKE_AUTOMOC ON)
    qt_add_executable(${NAME} ${SOURCE})
    if(WIN32)
        # Keeps QSettings off the real HKCU\Software\BATorrent (see the file).
        target_sources(${NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/winregsandbox.cpp)
    endif()
    target_link_libraries(${NAME} PRIVATE bat_test_core)
    # Test names stay ASCII: ctest hands each one to the exe as a filter, and on
    # Windows Catch2 reads argv in the ANSI codepage, so a name with an arrow or
    # an em dash matches nothing and the case fails with "No tests ran".
    # ctest runs every case as its own process, and the cases of one exe share
    # its test-mode AppData and settings (each one wipes them on start), so
    # under --parallel they serialize on a lock named after the exe.
    catch_discover_tests(${NAME} PROPERTIES RESOURCE_LOCK ${NAME})

    # --- Dr. Memory wrapper target ---
    if(BAT_DRMEMORY AND WIN32)
        find_program(DRMEMORY_EXE drmemory HINTS "C:/Program Files (x86)/Dr. Memory/bin")
        if(DRMEMORY_EXE)
            add_custom_target(${NAME}_drmemory
                COMMAND ${DRMEMORY_EXE}
                    -batch
                    -brief
                    -no_follow_children
                    -suppress ${CMAKE_CURRENT_SOURCE_DIR}/drmemory_suppress.txt
                    -- $<TARGET_FILE:${NAME}>
                DEPENDS ${NAME}
                WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
                COMMENT "Running Dr. Memory on ${NAME}..."
            )
        endif()
    endif()
endfunction()

# =============================================================================
#  TEST TARGETS
# =============================================================================
# libFuzzer harness for the untrusted-input parsers (clang only).
# Configure with -DBAT_FUZZ=ON, then: ./fuzz_nameparser -max_total_time=30
option(BAT_FUZZ "Build libFuzzer harnesses" OFF)
if(BAT_FUZZ)
    add_executable(fuzz_nameparser
        ${CMAKE_CURRENT_SOURCE_DIR}/fuzz_nameparser.cpp
        ${CMAKE_SOURCE_DIR}/src/services/metadata/nameparser.cpp
        ${CMAKE_SOURCE_DIR}/src/services/security/suspiciousscan.cpp
        ${CMAKE_SOURCE_DIR}/src/services/security/mediasniff.cpp
        ${CMAKE_SOURCE_DIR}/src/services/security/archivescan.cpp
        ${CMAKE_SOURCE_DIR}/src/services/metadata/releasegroup.cpp)   # archivescan asks it whose release an archive is
    target_compile_options(fuzz_nameparser PRIVATE -fsanitize=fuzzer,address,undefined -g)
    target_link_options(fuzz_nameparser PRIVATE -fsanitize=fuzzer,address,undefined)
    target_link_libraries(fuzz_nameparser PRIVATE Qt6::Core)
    target_include_directories(fuzz_nameparser PRIVATE ${CMAKE_SOURCE_DIR}/src)
    add_executable(fuzz_mediasniff
        ${CMAKE_CURRENT_SOURCE_DIR}/fuzz_mediasniff.cpp
        ${CMAKE_SOURCE_DIR}/src/services/security/mediasniff.cpp)
    target_compile_options(fuzz_mediasniff PRIVATE -fsanitize=fuzzer,address,undefined -g)
    target_link_options(fuzz_mediasniff PRIVATE -fsanitize=fuzzer,address,undefined)
    target_link_libraries(fuzz_mediasniff PRIVATE Qt6::Core)
    target_include_directories(fuzz_mediasniff PRIVATE ${CMAKE_SOURCE_DIR}/src)
    add_executable(fuzz_mediaframe
        ${CMAKE_CURRENT_SOURCE_DIR}/fuzz_mediaframe.cpp
        ${CMAKE_SOURCE_DIR}/src/ipc/mediaframe.cpp)
    target_compile_options(fuzz_mediaframe PRIVATE -fsanitize=fuzzer,address,undefined -g)
    target_link_options(fuzz_mediaframe PRIVATE -fsanitize=fuzzer,address,undefined)
    target_link_libraries(fuzz_mediaframe PRIVATE Qt6::Core Qt6::Multimedia)
    target_include_directories(fuzz_mediaframe PRIVATE ${CMAKE_SOURCE_DIR}/src)
    message(STATUS "[BAT] Fuzz harnesses ENABLED")
endif()

bat_add_test(test_security   test_security.cpp)
bat_add_test(test_memory     test_memory.cpp)
bat_add_test(test_unit       test_unit.cpp)
bat_add_test(test_nameparser test_nameparser.cpp)
bat_add_test(test_filegroups test_filegroups.cpp)
bat_add_test(test_episodegroup test_episodegroup.cpp)
bat_add_test(test_librarygroups test_librarygroups.cpp)
bat_add_test(test_bridge     test_bridge.cpp)
bat_add_test(test_gamesource test_gamesource.cpp)
bat_add_test(test_memguard   test_memguard.cpp)
bat_add_test(test_geoipdb    test_geoipdb.cpp)
bat_add_test(test_searchranker test_searchranker.cpp)
bat_add_test(test_gamereleasepick test_gamereleasepick.cpp)
bat_add_test(test_gameinstallstate test_gameinstallstate.cpp)
bat_add_test(test_playlog test_playlog.cpp)
bat_add_test(test_achievements test_achievements.cpp)
bat_add_test(test_achievementfiles test_achievementfiles.cpp)
bat_add_test(test_achievementwatch test_achievementwatch.cpp)
bat_add_test(test_logotone test_logotone.cpp)
bat_add_test(test_soundsynth test_soundsynth.cpp)
bat_add_test(test_hublogic test_hublogic.cpp)
bat_add_test(test_tmdbparse test_tmdbparse.cpp)
# the version a build reports, from the tag it was built for (cmake/BatVersion.cmake)
add_test(NAME version_from_tag COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/test_version.cmake)
bat_add_test(test_igdbparse test_igdbparse.cpp)
bat_add_test(test_addonparse test_addonparse.cpp)
bat_add_test(test_dubsources test_dubsources.cpp)
bat_add_test(test_discoverysearch test_discoverysearch.cpp)
bat_add_test(test_discoveryassemble test_discoveryassemble.cpp)
bat_add_test(test_discoveryfinish test_discoveryfinish.cpp)
bat_add_test(test_addonfinish test_addonfinish.cpp)
bat_add_test(test_sessionconfig test_sessionconfig.cpp)
bat_add_test(test_sessionresume test_sessionresume.cpp)
bat_add_test(test_sessionremove test_sessionremove.cpp)
bat_add_test(test_metadatamatch test_metadatamatch.cpp)
bat_add_test(test_gameexedetect test_gameexedetect.cpp)
bat_add_test(test_releasegroup test_releasegroup.cpp)
bat_add_test(test_contentlanguage test_contentlanguage.cpp)
bat_add_test(test_archivescan test_archivescan.cpp)
bat_add_test(test_logger test_logger.cpp)
target_compile_definitions(test_logger PRIVATE BAT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
bat_add_test(test_releasetrust test_releasetrust.cpp)
bat_add_test(test_ipblocklist  test_ipblocklist.cpp)
bat_add_test(test_contentprobe test_contentprobe.cpp)
bat_add_test(test_mediasniff test_mediasniff.cpp)
bat_add_test(test_mediaipc test_mediaipc.cpp)
target_compile_definitions(test_mediaipc PRIVATE BAT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
bat_add_test(test_mediasandbox test_mediasandbox.cpp)
bat_add_test(test_bandwidthschedule test_bandwidthschedule.cpp)
bat_add_test(test_magnettrackers test_magnettrackers.cpp)
bat_add_test(test_mkvchapters test_mkvchapters.cpp)
bat_add_test(test_aniskip test_aniskip.cpp)
bat_add_test(test_cinemeta test_cinemeta.cpp)
bat_add_test(test_streamrun test_streamrun.cpp)
bat_add_test(test_asstext test_asstext.cpp)
bat_add_test(test_rangeplan test_rangeplan.cpp)
bat_add_test(test_httpdownload test_httpdownload.cpp)
bat_add_test(test_httpdownloadmanager test_httpdownloadmanager.cpp)
# Not a test: tests/dubbench measures how well dubs are found (see its README).
qt_add_executable(dubbench dubbench/dubbench.cpp)
if(WIN32)
    target_sources(dubbench PRIVATE winregsandbox.cpp)
endif()
target_compile_definitions(dubbench PRIVATE BAT_QML_VIEWS="${CMAKE_SOURCE_DIR}/src/qml/views")
target_link_libraries(dubbench PRIVATE bat_test_core Qt6::Qml Qt6::Quick)
bat_add_test(test_filehostresolver test_filehostresolver.cpp)
bat_add_test(test_wireguardconfig test_wireguardconfig.cpp)
bat_add_test(test_vpnmanager test_vpnmanager.cpp)
bat_add_test(test_vpnwiring test_vpnwiring.cpp)
bat_add_test(test_alttap test_alttap.cpp)
bat_add_test(test_waitingfetch test_waitingfetch.cpp)
bat_add_test(test_playerprogram test_playerprogram.cpp)
bat_add_test(test_hiddengraphics test_hiddengraphics.cpp)
target_link_libraries(test_hiddengraphics PRIVATE Qt6::Quick)
bat_add_test(test_proxycontroller test_proxycontroller.cpp)
bat_add_test(test_settingshelpers test_settingshelpers.cpp)
bat_add_test(test_updatetrack test_updatetrack.cpp)
bat_add_test(test_fileassoc test_fileassoc.cpp)
bat_add_test(test_ipcprotocol test_ipcprotocol.cpp)
bat_add_test(test_debrid     test_debrid.cpp)
bat_add_test(test_streamorder test_streamorder.cpp)

# =============================================================================
#  QML layer (Qt Quick Test): drives real .qml components headless (offscreen).
#  Separate from the Catch2 suites: links the app resources qrc (so
#  qrc:/src/qml/* + the Theme singleton resolve) instead of COMMON_SOURCES.
# =============================================================================
find_package(Qt6 QUIET COMPONENTS Quick QuickTest Qml)
if(Qt6Quick_FOUND AND Qt6QuickTest_FOUND)
    set(CMAKE_AUTOMOC ON)
    qt_add_resources(QML_TEST_RES ${CMAKE_SOURCE_DIR}/src/resources.qrc)
    qt_add_executable(test_qml ${CMAKE_CURRENT_SOURCE_DIR}/qml/main.cpp ${QML_TEST_RES}
        ${CMAKE_SOURCE_DIR}/src/app/tinticon.cpp
        ${CMAKE_SOURCE_DIR}/src/bridges/isolatedmediaplayer.cpp
        ${CMAKE_SOURCE_DIR}/src/services/subtitles/asstext.cpp
        ${CMAKE_SOURCE_DIR}/src/ipc/mediaframe.cpp
        ${CMAKE_SOURCE_DIR}/src/ipc/sharedsegment.cpp
        ${CMAKE_SOURCE_DIR}/src/ipc/mediafeed.cpp
        ${CMAKE_SOURCE_DIR}/src/ipc/mediachannel.cpp
        ${CMAKE_SOURCE_DIR}/src/ipc/playerprogram.cpp)
    if(WIN32)
        target_sources(test_qml PRIVATE ${CMAKE_SOURCE_DIR}/src/ipc/appcontainer_win.cpp)
        target_link_libraries(test_qml PRIVATE userenv version)
    endif()
    target_compile_definitions(test_qml PRIVATE
        QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    target_include_directories(test_qml PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_qml PRIVATE Qt6::Quick Qt6::QuickTest Qt6::Qml Qt6::Gui Qt6::Multimedia Qt6::Network)
    add_test(NAME test_qml COMMAND test_qml)
    # Offscreen QPA so it runs in CI / over SSH with no display.
    set_tests_properties(test_qml PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    list(APPEND BAT_QML_TEST_DEP test_qml)
else()
    message(STATUS "[BAT] Qt Quick Test not found — skipping test_qml")
endif()

# =============================================================================
#  Convenience: run all analysis tools
# =============================================================================
add_custom_target(check
    COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure -C $<CONFIG>
    DEPENDS test_security test_memory test_unit test_nameparser test_bridge test_gamesource
            test_gamereleasepick test_gameinstallstate test_playlog test_achievements test_achievementfiles test_achievementwatch test_logotone test_soundsynth test_searchranker test_releasegroup
            test_contentlanguage test_releasetrust test_archivescan test_logger
            test_sessionresume test_sessionremove test_metadatamatch test_sessionconfig
            test_addonparse test_tmdbparse test_igdbparse test_settingshelpers
            test_discoveryassemble test_discoverysearch test_discoveryfinish
            test_addonfinish test_hublogic
    COMMENT "Running all BATorrent tests..."
)
