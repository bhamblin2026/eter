cmake_minimum_required(VERSION 3.21)
project(eter VERSION 0.168.0 LANGUAGES C CXX)
if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets Sql Network)
find_package(Threads REQUIRED)

# MP3 kódoló az adásrögzítéshez (LAME, LGPL). Statikusan linkelve, ha van (Ubuntu: libmp3lame-dev, MSYS2: lame).
find_path(LAME_INCLUDE_DIR lame/lame.h)
find_library(LAME_LIBRARY NAMES libmp3lame.a mp3lame)
if(NOT LAME_INCLUDE_DIR OR NOT LAME_LIBRARY)
    message(FATAL_ERROR "Nincs LAME (MP3 kódoló). Ubuntu: sudo apt install libmp3lame-dev; MSYS2: pacman -S mingw-w64-ucrt-x86_64-lame")
endif()

# Ogg Vorbis kódoló a streameléshez (BSD licenc). Statikusan linkelve, ha van (Ubuntu: libvorbis-dev, MSYS2: libvorbis).
find_path(VORBIS_INCLUDE_DIR vorbis/vorbisenc.h)
find_library(VORBISENC_LIBRARY NAMES libvorbisenc.a vorbisenc)
find_library(VORBIS_LIBRARY NAMES libvorbis.a vorbis)
find_library(OGG_LIBRARY NAMES libogg.a ogg)
if(NOT VORBIS_INCLUDE_DIR OR NOT VORBISENC_LIBRARY OR NOT VORBIS_LIBRARY OR NOT OGG_LIBRARY)
    message(FATAL_ERROR "Nincs libvorbis (Ogg Vorbis kódoló). Ubuntu: sudo apt install libvorbis-dev; MSYS2: pacman -S mingw-w64-ucrt-x86_64-libvorbis")
endif()

# Statikus, csak hangot dekódoló FFmpeg (scripts/build_ffmpeg.sh állítja elő)
set(FFMPEG_ROOT "${CMAKE_SOURCE_DIR}/third_party/ffmpeg" CACHE PATH "FFmpeg telepítési könyvtár")
if(NOT EXISTS "${FFMPEG_ROOT}/lib/libavformat.a")
    message(FATAL_ERROR "Nincs FFmpeg itt: ${FFMPEG_ROOT}. Futtasd előbb: scripts/build_ffmpeg.sh")
endif()

add_executable(eter
    src/main.cpp
    src/i18n.cpp
    src/i18n_en.cpp
    src/i18n_de.cpp
    src/i18n_nl.cpp
    src/i18n_pt.cpp
    src/i18n_fr.cpp
    src/audio/Decoder.cpp
    src/audio/FileTags.cpp
    src/db/Dialect.cpp
    src/db/DbMode.cpp
    src/db/DbMigrate.cpp
    src/db/ServerMonitor.cpp
    src/ui/ServerConfigDialog.cpp
    src/ui/UiCustom.cpp
    src/ui/UiCustomEditor.cpp
    src/ui/MainWindowUiCustom.cpp
    src/ui/MainWindowUsers.cpp src/ui/Workspaces.cpp src/ui/Workspaces.h src/ui/SettingsUsers.cpp src/ui/UserSwitchDialog.h
    src/ui/MainWindowServer.cpp
    src/core/TagSync.cpp
    src/ui/TagRereadDialog.cpp
    src/audio/Source.cpp
    src/audio/MicChannel.cpp
    src/audio/Stretch.cpp
    third_party/qrcodegen/qrcodegen.cpp
    third_party/soundtouch/TDStretch.cpp
    third_party/soundtouch/FIFOSampleBuffer.cpp
    third_party/soundtouch/cpu_detect_x86.cpp
    src/audio/Stream.cpp
    src/audio/Engine.cpp
    src/ui/Theme.cpp
    src/ui/Widgets.cpp
    src/ui/PlayerWidget.cpp
    src/ui/PlayerStrip.cpp
    src/db/Database.cpp
    src/db/ServerSync.cpp
    src/ui/MainWindow.cpp
    src/ui/Library.cpp
    src/ui/ListImportDialog.cpp
    src/core/ListImport.cpp
    src/ui/LibraryTools.cpp
    src/ui/LibraryTree.cpp
    src/ui/LoggerWeekGrid.cpp
    src/ui/StudioClock.cpp
    src/ui/Shortcuts.cpp
    src/ui/MainWindowShortcuts.cpp
    src/ui/SettingsShortcuts.cpp
    src/ui/CommandPalette.cpp
    src/net/SelfCert.cpp src/net/MicServer.cpp src/net/RemoteMic.cpp src/net/RemoteVt.cpp src/ui/MainWindowVt.cpp src/ui/VtInboxDialog.cpp src/ui/MainWindowRemoteMic.cpp src/ui/MainWindowWebLog.cpp src/ui/MainWindowWebSchedule.cpp src/ui/SettingsRemoteMic.cpp src/ui/RemoteMicPanel.cpp
    src/ui/SettingsTransfer.cpp
    src/net/RemoteControl.cpp
    src/ui/MainWindowRemote.cpp
    src/ui/SettingsRemoteControl.cpp
    src/ui/Splash.cpp
    src/ui/InfoWindow.cpp
    src/ui/MixPreview.cpp
    src/midi/MidiIn.cpp
    src/midi/MidiControl.cpp
    src/ember/EmberClient.cpp src/ember/ConsoleControl.cpp src/ui/MainWindowConsole.cpp src/ui/SettingsConsole.cpp src/ui/ConsoleDialogs.cpp src/ui/MainWindowProgram.cpp src/ui/ProgramDialog.cpp
    src/core/ScreenGuard.cpp src/core/DayPlan.cpp src/core/LogImport.cpp src/ui/MainWindowLocks.cpp src/ui/MainWindowStart.cpp src/ui/MainWindowUnattended.cpp src/ui/MainWindowProgress.cpp src/ui/MainWindowBlocks.cpp src/ui/AdFillEditor.cpp src/ui/AirProgress.cpp src/ui/MainWindowEmergency.cpp src/ui/Access.cpp src/ui/AccessDialogs.cpp src/ui/MainWindowAccess.cpp src/ui/MainWindowBuses.cpp src/core/CartNumbers.cpp src/core/CartRotation.cpp src/ui/CartDialog.cpp src/ui/MainWindowRotation.cpp src/ui/IntroCheckDialog.cpp src/ui/NumbersDialog.cpp src/ui/SettingsNumbers.cpp src/ui/MainWindowNumbers.cpp src/ui/SettingsBuses.cpp src/ui/BusMeters.cpp src/core/BusConfig.cpp src/ui/SettingsAccess.cpp src/core/Station.cpp src/core/Paths.cpp src/ui/SettingsStorage.cpp src/ui/EmergencyPlayout.cpp src/ui/SettingsEmergency.cpp src/ui/DayLogDialogs.cpp src/ui/LogImportDialog.cpp
    src/ui/PlaylistTable.cpp
    src/ui/SchedulerPage.cpp
    src/ui/SchedulerWeights.cpp
    src/ui/ArtistGroupsDialog.cpp
    src/ui/FirstStartWizard.cpp
    src/ui/PresenterView.cpp
    src/ui/SettingsPresenter.cpp
    src/ui/MixEditorPage.cpp
    src/ui/PlaylistEditorPage.cpp
    src/ui/PlaylistEditorDay.cpp
    src/ui/CartwallPanel.cpp
    src/ui/EqDialog.cpp
    src/ui/ItemEditor.cpp
    src/ui/AnalyzeNowDialog.cpp
    src/ui/SongSearchDialog.cpp
    src/ui/TimedEventsPage.cpp
    src/ui/MiniMix.cpp
    src/sched/Scheduler.cpp
    src/sched/ExternalPlaylist.cpp
    src/ui/SettingsDialog.cpp
    src/net/Remote.cpp
    src/net/WebSync.cpp
    src/net/Webhooks.cpp
    src/net/UpdateCheck.cpp
    src/net/ArtistInfo.cpp
    src/net/SongSearch.cpp
    src/net/StreamFetcher.cpp
    src/ui/RemoteEditor.cpp
    src/core/FileCheck.cpp
    src/core/FolderWatch.cpp
    src/sched/AdPlanner.cpp
    src/ui/AdsPage.cpp
    src/ui/AdReportDialog.cpp
    src/core/NowPlaying.cpp
    src/core/LibraryAnalyzer.cpp
    src/ui/ChannelMixer.cpp
    src/ui/MixdownPage.cpp
    src/audio/Mixdown.cpp
    src/core/CrashReport.cpp
    src/core/Diag.cpp
    src/core/Autostart.cpp
    src/core/Unattended.cpp
    src/core/ExternalEditor.cpp
    src/core/StationTime.cpp src/core/Secrets.cpp src/core/ErrorLog.cpp
    src/core/BadFiles.cpp
    src/ui/MainWindowFiles.cpp
    src/ui/MainWindowTiming.cpp
    src/ui/PlaylistBar.cpp src/ui/PlaylistBar.h
    src/ui/MainWindowStretch.cpp
    src/ui/MainWindowAudio.cpp
    src/ui/MainWindowClip.cpp
    src/ui/MainWindowMic.cpp
    src/ui/QuickVtDialog.cpp
    src/ui/TransOutEdit.cpp
    src/ui/MainWindowUpdateCheck.cpp
    src/ui/MainWindowRequests.cpp
    src/ui/MainWindowHooks.cpp
    src/ui/MainWindowUpload.cpp
    src/ui/MainWindowBackup.cpp
    src/ui/MainWindowDatabase.cpp
    src/ui/BackupWindow.cpp
    src/ui/BackupSync.cpp
    src/audio/ProgramLogger.cpp
    src/audio/TalkRecorder.cpp
    src/audio/Analysis.cpp
    src/audio/IntroDetect.cpp
    src/audio/VocalNet.cpp
    src/audio/SmartMix.cpp
    src/stream/StreamEncoder.cpp
    src/stream/StreamManager.cpp
    src/stream/Processor.cpp
    src/ui/StreamPage.cpp
    src/ui/SystemPage.cpp
    src/ui/MainWindowSystem.cpp
    src/ui/MainWindowProduction.cpp
    src/ui/MainWindowTransfer.cpp
    src/ui/ItemTransferDialogs.cpp
    src/core/ItemPackage.cpp
    src/net/ItemSender.cpp
    src/net/RemoteSync.cpp
    src/net/AudioFetcher.cpp
    src/ui/MainWindowSync.cpp
    src/ui/RemoteProduction.cpp
    src/ui/RemoteSchedule.cpp
    src/ui/MainWindowSchedule.cpp
    src/ui/MainWindowAds.cpp
    src/ui/MainWindowLive.cpp
    src/ui/RemoteLive.cpp
    src/ui/SettingsProgram.cpp
    src/ui/RemoteAds.cpp
    src/ui/RequestsPanel.cpp
    src/ui/RemoteLogDialog.cpp
    src/core/RemoteLog.cpp
    src/ui/ProductionPage.cpp
    src/ui/SpotEditor.cpp
    src/ui/RecorderDialog.cpp
    src/audio/Loudness.cpp
    src/core/LoudnessScanner.cpp
    src/ui/SettingsExternal.cpp
    src/ui/SettingsWebhooks.cpp
    src/ui/SettingsDiag.cpp
    src/ui/SettingsStation.cpp src/ui/SettingsTime.cpp
    src/ui/NotesPanel.cpp
    src/ui/DockPanels.cpp
    src/ui/MainWindowDocks.cpp
    resources/resources.qrc
)

# libsodium: az Ed25519 aláírások a távoli vezérléshez (docs/remote-control.md). Statikusan, ha van.
find_path(SODIUM_INCLUDE_DIR sodium.h)
find_library(SODIUM_LIBRARY NAMES libsodium.a sodium)
if(NOT SODIUM_INCLUDE_DIR OR NOT SODIUM_LIBRARY)
    message(FATAL_ERROR "libsodium kell (Debian/Ubuntu: libsodium-dev; MSYS2: mingw-w64-ucrt-x86_64-libsodium; Homebrew: libsodium)")
endif()

target_include_directories(eter PRIVATE src third_party third_party/soundtouch "${FFMPEG_ROOT}/include" "${LAME_INCLUDE_DIR}" "${VORBIS_INCLUDE_DIR}" "${SODIUM_INCLUDE_DIR}")
target_compile_definitions(eter PRIVATE ETER_VERSION="${PROJECT_VERSION}" SOUNDTOUCH_DISABLE_X86_OPTIMIZATIONS=1 SOUNDTOUCH_FLOAT_SAMPLES=1)
target_compile_options(eter PRIVATE -Wall -Wextra)
set_source_files_properties(src/audio/Engine.cpp PROPERTIES COMPILE_OPTIONS "-w")  # miniaudio figyelmeztetései
set_source_files_properties(third_party/soundtouch/TDStretch.cpp third_party/soundtouch/FIFOSampleBuffer.cpp third_party/soundtouch/cpu_detect_x86.cpp
    PROPERTIES COMPILE_OPTIONS "-w" SKIP_AUTOMOC ON)

target_link_libraries(eter PRIVATE
    Qt6::Widgets
    Qt6::Sql
    Qt6::Network
    "${FFMPEG_ROOT}/lib/libavformat.a"
    "${FFMPEG_ROOT}/lib/libavcodec.a"
    "${FFMPEG_ROOT}/lib/libswresample.a"
    "${FFMPEG_ROOT}/lib/libavutil.a"
    "${LAME_LIBRARY}"
    "${VORBISENC_LIBRARY}" "${VORBIS_LIBRARY}" "${OGG_LIBRARY}"
    "${SODIUM_LIBRARY}"
    Threads::Threads ${CMAKE_DL_LIBS} m
)
if(SODIUM_LIBRARY MATCHES "\\.a$")
    target_compile_definitions(eter PRIVATE SODIUM_STATIC=1)
endif()
if(WIN32)
    # Windows: ablakos program (konzol nélkül), ikonnal és verzióadatokkal; a windows.h ne definiáljon min/max makrót.
    set_target_properties(eter PROPERTIES WIN32_EXECUTABLE ON)
    target_compile_definitions(eter PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    configure_file(packaging/eter.rc.in "${CMAKE_BINARY_DIR}/eter.rc" @ONLY)
    target_sources(eter PRIVATE "${CMAKE_BINARY_DIR}/eter.rc")
    target_link_libraries(eter PRIVATE bcrypt crypt32 ole32 winmm psapi)   # a statikus FFmpeg és a miniaudio rendszerkönyvtárai
    # Az MSYS2 újabb LAME csomagja a beépített MP3 dekódolója helyett az mpg123-at használja: a statikus libmp3lame.a
    # mellé ez is kell (különben „undefined reference to mpg123_init”). Statikusan, ha van; különben a DLL-je.
    find_library(MPG123_LIBRARY NAMES libmpg123.a mpg123)
    if(MPG123_LIBRARY)
        target_link_libraries(eter PRIVATE "${MPG123_LIBRARY}" shlwapi)
    endif()
elseif(APPLE)
    # macOS (Apple Silicon és Intel): alkalmazáscsomag (Eter.app); a miniaudio a CoreAudio-t használja.
    set_target_properties(eter PROPERTIES
        MACOSX_BUNDLE ON
        # Saját sablon: a mikrofon használatának indoklása nélkül a macOS a bemenet megnyitásakor bezárná a programot.
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/packaging/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "Éter"
        MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.laczfy001.eter"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_ICON_FILE "eter.icns"
        MACOSX_BUNDLE_COPYRIGHT "Éter – https://eter.co.hu")
    target_link_libraries(eter PRIVATE "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
    # Az újabb LAME csomagok (Homebrew is) az mpg123-mal dekódolnak: ha van, ez is kell a statikus libmp3lame.a mellé.
    find_library(MPG123_LIBRARY NAMES libmpg123.a mpg123)
    if(MPG123_LIBRARY)
        target_link_libraries(eter PRIVATE "${MPG123_LIBRARY}")
    endif()
    if(EXISTS "${CMAKE_BINARY_DIR}/eter.icns")
        target_sources(eter PRIVATE "${CMAKE_BINARY_DIR}/eter.icns")
        set_source_files_properties("${CMAKE_BINARY_DIR}/eter.icns" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    endif()
    target_link_options(eter PRIVATE -rdynamic)
else()
    # -rdynamic: összeomláskor a hívási láncban a függvények neve is látszik (core/CrashReport).
    target_link_options(eter PRIVATE -Wl,-Bsymbolic -rdynamic)
endif()

install(TARGETS eter RUNTIME DESTINATION bin BUNDLE DESTINATION .)
if(UNIX AND NOT APPLE)
    install(FILES packaging/eter.desktop DESTINATION share/applications)
endif()
