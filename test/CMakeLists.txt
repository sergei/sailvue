include(FetchContent)

find_package(Qt6 COMPONENTS Gui)
find_package(Qt6 COMPONENTS Qml)
find_package(Qt6 COMPONENTS Location)

FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.17.0
)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
# Its headers with -I, not -isystem: Apple's compiler looks in /usr/local/include before the latter, and there may be
# another gtest there
set_target_properties(gtest gtest_main PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "")

add_executable (TestPolars
        ../navcomputer/polars.h
        ../navcomputer/polars.cpp
        ../navcomputer/SurfDetector.cpp
        ../navcomputer/NavStats.cpp
        ../navcomputer/RaceResults.cpp
        ../navcomputer/CourseEvents.cpp
        ../navcomputer/AutoChapters.cpp
        ../navcomputer/GyroSync.cpp
        ../navcomputer/ToneDetector.cpp
        ../ffmpeg/AudioReader.cpp
        ../Insta360/Insta360Gyro.cpp
        ../navcomputer/Chapter.cpp
        ../navcomputer/RaceData.cpp
        ../navcomputer/GpxRoute.cpp
        ../navcomputer/AisTrack.cpp
        ../navcomputer/RaceTrackFilter.cpp
        ../navcomputer/RaceTracksSettings.cpp
        ../navcomputer/CurrentField.cpp
        ../n2k/AisReader.cpp
        ../magnetic/wmm.c
        ../magnetic/GeomagnetismLibrary.c
        ../magnetic/mem_file.c

        ../n2k/geo/Quantity.cpp
        ../n2k/YdvrReader.cpp
        ../n2k/canboat/analyzer/pgn.c
        ../n2k/canboat/analyzer/pgn.h
        ../n2k/canboat/analyzer/lookup.c
        ../n2k/canboat/analyzer/lookup.h
        ../n2k/canboat/analyzer/print.c
        ../n2k/canboat/analyzer/fieldtype.c
        ../n2k/canboat/analyzer/fieldtype.h
        ../n2k/canboat/common/common.c
        ../n2k/canboat/common/utf.c
        ../n2k/YdvrReader.cpp
        ../n2k/YdvrReader.h
        ../n2k/InitCanBoat.c
        ../n2k/InitCanBoat.h

        ../movie/OverlayMaker.cpp
        ../movie/PolarOverlayMaker.cpp
        ../movie/RudderOverlayMaker.cpp
        ../movie/InstrOverlayMaker.cpp
        ../movie/StartTimerOverlayMaker.cpp
        ../movie/PilotClipOverlayMaker.cpp
        ../movie/MovieProducer.cpp
        ../movie/MapSource.cpp
        ../movie/MapAnimation.cpp
        ../movie/CurrentParticles.cpp
        ../movie/CurrentSource.cpp
        ../movie/RouteAnimationMaker.cpp
        ../movie/RaceAnimationMaker.cpp
        ../movie/MarkCloseUpMaker.cpp
        ../adobe_premiere/PremiereManifest.cpp
        ../adobe_premiere/PremiereTemplate.cpp
        ../adobe_premiere/PremiereCut.cpp
        ../adobe_premiere/RaceFacts.cpp
        ../Insta360/Insta360.cpp
        ../cameras/CameraBase.cpp
        ../ffmpeg/FFMpeg.cpp

        ../utils/Caffeine.cpp
        ../utils/PathUtils.cpp

        test_polars.cpp
        test_median.cpp
        test_overlays.cpp
        test_premiere_manifest.cpp
        test_premiere_cut.cpp
        test_race_facts.cpp
        test_n2k.cpp
        test_surf_detector.cpp
        test_auto_chapters.cpp
        test_insta360.cpp
        test_gyro_sync.cpp
        test_tone_detector.cpp
        test_gpx_route.cpp
        test_route_animation.cpp
        test_race_tracks.cpp
        test_currents.cpp
        test_path_utils.cpp
        test_dialog_folders.cpp
        test_project.cpp
        ../gui/Project.cpp
        ../gui/Workflow.cpp
        ../gui/DialogFolders.cpp
        ../gui/DialogFolders.h
        test_narration.cpp
        test_workflow.cpp
        ../gui/NarrationRunner.cpp
        ../gui/NarrationRunner.h
        ../gui/SrtModel.cpp
        ../gui/SrtModel.h
        )

target_include_directories(TestPolars PUBLIC
        ../libInterpolate/src
        ..
        ../gui
        ../n2k/canboat/analyzer
        ../n2k/canboat/common
)

target_link_libraries(TestPolars
        PRIVATE
        gtest_main
        Qt::Gui
        Qt::Network
        Qt::Qml
        Qt::LocationPrivate
        Qt::CorePrivate
        Qt::Positioning
        PkgConfig::FFMPEG
        ZLIB::ZLIB

        )

add_test (NAME MyTest COMMAND TestPolars WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
