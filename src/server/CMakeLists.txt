if(APPLE)
    project(server LANGUAGES C CXX OBJC OBJCXX)
else()
    project(server LANGUAGES C CXX)
endif()

find_package(Qt6 REQUIRED COMPONENTS Network Svg)
find_package(Poco 1.15.2 REQUIRED XML Net NetSSL Crypto)
find_package(sentry REQUIRED)

set(CMAKE_AUTOMOC TRUE)
set(CMAKE_AUTOUIC TRUE)
set(CMAKE_AUTORCC TRUE)

add_definitions(-DUNICODE)
add_definitions(-D_UNICODE)

add_subdirectory(vfs)

if(UNIX AND NOT APPLE)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fPIE")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fPIE")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -pie")
endif()

if(WIN32)
    # Set stack size
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /STACK:0x4000000")
    # Set no manifest
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /MANIFEST:NO")
endif()

# Sources
set(KDRIVE_RC_SRC ../../client.qrc)
if(EXISTS "${KDRIVE_THEME_DIR}/theme.qrc")
    list(APPEND KDRIVE_RC_SRC ${KDRIVE_THEME_DIR}/theme.qrc)
    set(theme_dir ${KDRIVE_THEME_DIR}/theme)
else()
    list(APPEND KDRIVE_RC_SRC ../../theme.qrc)
    set(theme_dir ${CMAKE_SOURCE_DIR}/theme)
endif()

set(server_SRCS
    appserver.h appserver.cpp
    fileopeninghandler.h fileopeninghandler.cpp
    comm/oldcommserver.h comm/oldcommserver.cpp
    comm/abstractcommchannel.h comm/abstractcommchannel.cpp
    comm/abstractcommserver.h
    comm/commmanager.h comm/commmanager.cpp
    comm/guicommserver.h comm/guicommserver.cpp
    comm/guijobmanager.h comm/guijobmanager.cpp
    comm/guijobs/abstractguijob.h comm/guijobs/abstractguijob.cpp
    comm/guijobs/guijobfactory.h comm/guijobs/guijobfactory.cpp
    comm/guijobs/loginrequesttokenjob.h comm/guijobs/loginrequesttokenjob.cpp
    comm/guijobs/nodepathjob.h comm/guijobs/nodepathjob.cpp
    comm/guijobs/unknownrequestjob.h comm/guijobs/unknownrequestjob.cpp
    comm/guijobs/userdbidlistjob.h comm/guijobs/userdbidlistjob.cpp
    comm/guijobs/userinfolistjob.h comm/guijobs/userinfolistjob.cpp
    comm/guijobs/userdeletejob.h comm/guijobs/userdeletejob.cpp
    comm/guijobs/useravailabledrivesjob.h comm/guijobs/useravailabledrivesjob.cpp
    comm/guijobs/accountinfolistjob.h comm/guijobs/accountinfolistjob.cpp
    comm/guijobs/driveinfolistjob.h comm/guijobs/driveinfolistjob.cpp
    comm/guijobs/driveupdatejob.h comm/guijobs/driveupdatejob.cpp
    comm/guijobs/drivedeletejob.h comm/guijobs/drivedeletejob.cpp
    comm/guijobs/drivesearchjob.h comm/guijobs/drivesearchjob.cpp
    comm/guijobs/syncinfolistjob.h comm/guijobs/syncinfolistjob.cpp
    comm/guijobs/syncofflinefilessizejob.h comm/guijobs/syncofflinefilessizejob.cpp
    comm/guijobs/syncstartjob.h comm/guijobs/syncstartjob.cpp
    comm/guijobs/syncstopjob.h comm/guijobs/syncstopjob.cpp
    comm/guijobs/syncstatusjob.h comm/guijobs/syncstatusjob.cpp
    comm/guijobs/abstractsyncaddjob.h comm/guijobs/abstractsyncaddjob.cpp

    comm/guijobs/syncaddjob.h comm/guijobs/syncaddjob.cpp
    comm/guijobs/syncadd2job.h comm/guijobs/syncadd2job.cpp
    comm/guijobs/syncstartafterloginjob.h comm/guijobs/syncstartafterloginjob.cpp
    comm/guijobs/syncdeletejob.h comm/guijobs/syncdeletejob.cpp
    comm/guijobs/syncgetpubliclinkurljob.h comm/guijobs/syncgetpubliclinkurljob.cpp
    comm/guijobs/syncgetprivatelinkurljob.h comm/guijobs/syncgetprivatelinkurljob.cpp
    comm/guijobs/synctriggerprogressupdatejob.h comm/guijobs/synctriggerprogressupdatejob.cpp
    comm/guijobs/syncsetsupportsvirtualfilesjob.h comm/guijobs/syncsetsupportsvirtualfilesjob.cpp
    comm/guijobs/syncacknowledgemanydeletesjob.h comm/guijobs/syncacknowledgemanydeletesjob.cpp
    comm/guijobs/fileopeningcanceljob.h comm/guijobs/fileopeningcanceljob.cpp

    comm/guijobs/blacklistednodelistjob.h comm/guijobs/blacklistednodelistjob.cpp
    comm/guijobs/blacklistednodesetlistjob.h comm/guijobs/blacklistednodesetlistjob.cpp
    comm/guijobs/nodeinfojob.h comm/guijobs/nodeinfojob.cpp
    comm/guijobs/nodesubfoldersjob.h comm/guijobs/nodesubfoldersjob.cpp
    comm/guijobs/nodesubfolders2job.h comm/guijobs/nodesubfolders2job.cpp
    comm/guijobs/nodefoldersizejob.h comm/guijobs/nodefoldersizejob.cpp
    comm/guijobs/nodecreatemissingfoldersjob.h comm/guijobs/nodecreatemissingfoldersjob.cpp
    comm/guijobs/nodeconflictinfojob.h comm/guijobs/nodeconflictinfojob.cpp

        comm/guijobs/errorlistjob.h comm/guijobs/errorlistjob.cpp
    comm/guijobs/errordeletejob.h comm/guijobs/errordeletejob.cpp
    comm/guijobs/errorsyncrefreshjob.h comm/guijobs/errorsyncrefreshjob.cpp
    comm/guijobs/abstracterrorresolveconflictsjob.h comm/guijobs/abstracterrorresolveconflictsjob.cpp
    comm/guijobs/errorresolveconflictsjob.h comm/guijobs/errorresolveconflictsjob.cpp
    comm/guijobs/errorresolveconflictsquickjob.h comm/guijobs/errorresolveconflictsquickjob.cpp

    comm/guijobs/excltemplgetexcludedjob.h comm/guijobs/excltemplgetexcludedjob.cpp
    comm/guijobs/excltemplgetlistjob.h comm/guijobs/excltemplgetlistjob.cpp
    comm/guijobs/excltemplsetlistjob.h comm/guijobs/excltemplsetlistjob.cpp
    comm/guijobs/parametersinfojob.h comm/guijobs/parametersinfojob.cpp
    comm/guijobs/parametersupdatejob.h comm/guijobs/parametersupdatejob.cpp

    comm/guijobs/utilitybestvfsavailablemodejob.h comm/guijobs/utilitybestvfsavailablemodejob.cpp
    comm/guijobs/utilityfindgoodpathfornewsyncjob.h comm/guijobs/utilityfindgoodpathfornewsyncjob.cpp
    comm/guijobs/utilityispathvalidfornewsyncjob.h comm/guijobs/utilityispathvalidfornewsyncjob.cpp
    comm/guijobs/utilityactivateloadinfojob.h comm/guijobs/utilityactivateloadinfojob.cpp
    comm/guijobs/utilitycheckcommstatusjob.h comm/guijobs/utilitycheckcommstatusjob.cpp
    comm/guijobs/utilityhassystemlaunchonstartupjob.h comm/guijobs/utilityhassystemlaunchonstartupjob.cpp
    comm/guijobs/utilitysetappstatejob.h comm/guijobs/utilitysetappstatejob.cpp
    comm/guijobs/utilitygetappstatejob.h comm/guijobs/utilitygetappstatejob.cpp
    comm/guijobs/utilitysendlogtosupportjob.h comm/guijobs/utilitysendlogtosupportjob.cpp
    comm/guijobs/utilitycancellogtosupportjob.h comm/guijobs/utilitycancellogtosupportjob.cpp
    comm/guijobs/utilitygetlogestimatedsizejob.h comm/guijobs/utilitygetlogestimatedsizejob.cpp
    comm/guijobs/utilityquitjob.h comm/guijobs/utilityquitjob.cpp
    comm/guijobs/utilitysendappstarttracejob.h comm/guijobs/utilitysendappstarttracejob.cpp

    comm/guijobs/updaterversioninfojob.h comm/guijobs/updaterversioninfojob.cpp
    comm/guijobs/updaterstatejob.h comm/guijobs/updaterstatejob.cpp
    comm/guijobs/updaterstartinstallerjob.h comm/guijobs/updaterstartinstallerjob.cpp
    comm/guijobs/updaterskipversionjob.h comm/guijobs/updaterskipversionjob.cpp

    comm/guijobs/signaluseraddedjob.h comm/guijobs/signaluseraddedjob.cpp
    comm/guijobs/signaluserupdatedjob.h comm/guijobs/signaluserupdatedjob.cpp
    comm/guijobs/signaluserremovedjob.h comm/guijobs/signaluserremovedjob.cpp
    comm/guijobs/signalaccountaddedjob.h comm/guijobs/signalaccountaddedjob.cpp
    comm/guijobs/signalaccountupdatedjob.h comm/guijobs/signalaccountupdatedjob.cpp
    comm/guijobs/signalaccountremovedjob.h comm/guijobs/signalaccountremovedjob.cpp
    comm/guijobs/signaldriveaddedjob.h comm/guijobs/signaldriveaddedjob.cpp
    comm/guijobs/signaldriveupdatedjob.h comm/guijobs/signaldriveupdatedjob.cpp
    comm/guijobs/signaldriveremovedjob.h comm/guijobs/signaldriveremovedjob.cpp
    comm/guijobs/signalsyncaddedjob.h comm/guijobs/signalsyncaddedjob.cpp
    comm/guijobs/signalsyncremovedjob.h comm/guijobs/signalsyncremovedjob.cpp
    comm/guijobs/signalsyncprogressinfojob.h comm/guijobs/signalsyncprogressinfojob.cpp
    comm/guijobs/signalsynccompleteditemjob.h comm/guijobs/signalsynccompleteditemjob.cpp
    comm/guijobs/signalsyncupdatedjob.h comm/guijobs/signalsyncupdatedjob.cpp
    comm/guijobs/signalloginsendauthorizationcodejob.h comm/guijobs/signalloginsendauthorizationcodejob.cpp
    comm/guijobs/signalsyncnotifymanydeletesjob.h comm/guijobs/signalsyncnotifymanydeletesjob.cpp
    comm/guijobs/signalfileopeningstatusjob.h comm/guijobs/signalfileopeningstatusjob.cpp
    comm/guijobs/signalerroraddedjob.h comm/guijobs/signalerroraddedjob.cpp
    comm/guijobs/signalerrorremovedjob.h comm/guijobs/signalerrorremovedjob.cpp
    comm/guijobs/signalupdatershowdialogjob.h comm/guijobs/signalupdatershowdialogjob.cpp
    comm/guijobs/signalupdaterstatechangedjob.h comm/guijobs/signalupdaterstatechangedjob.cpp
    comm/guijobs/signalutilityshownotificationjob.h comm/guijobs/signalutilityshownotificationjob.cpp
    comm/guijobs/signalutilityshowsettingsjob.h comm/guijobs/signalutilityshowsettingsjob.cpp
    comm/guijobs/signalutilityshowsynthesisjob.h comm/guijobs/signalutilityshowsynthesisjob.cpp
    comm/guijobs/signalutilityloguploadstatejob.h comm/guijobs/signalutilityloguploadstatejob.cpp
    comm/guijobs/signalutilityquitjob.h comm/guijobs/signalutilityquitjob.cpp

    migration/migrationparams.h migration/migrationparams.cpp
    requests/serverrequests.h requests/serverrequests.cpp
    requests/syncfolderallowedchecker.h requests/syncfolderallowedchecker.cpp
    requests/offlinefilessizeestimator.h requests/offlinefilessizeestimator.cpp
    app_resources.rc
)

set(updater_SRCS
    updater/abstractupdater.h updater/abstractupdater.cpp
    updater/updatemanager.h updater/updatemanager.cpp
    updater/versionretriever.h updater/versionretriever.cpp
)

if(APPLE OR WIN32)
    list(APPEND server_SRCS comm/extcommserver.h comm/extcommserver.cpp)
    list(APPEND server_SRCS comm/extjobmanager.h comm/extjobmanager.cpp)
    list(APPEND server_SRCS comm/extensionjob.h comm/extensionjob.cpp)
endif()

if(APPLE)
    list(APPEND server_SRCS comm/abstractcommserver_mac.h comm/abstractcommserver_mac.mm)
    list(APPEND server_SRCS comm/xpccommserver_mac.h comm/xpccommserver_mac.mm)
    list(APPEND server_SRCS comm/extcommserver_mac.mm)
    list(APPEND server_SRCS comm/guicommserver_mac.mm)
    list(APPEND server_SRCS comm/guijobs/exclappgetlistjob.h comm/guijobs/exclappgetlistjob.cpp)
    list(APPEND server_SRCS comm/guijobs/exclappsetlistjob.h comm/guijobs/exclappsetlistjob.cpp)
    list(APPEND server_SRCS comm/guijobs/exclappgetfetchingapplistjob.h comm/guijobs/exclappgetfetchingapplistjob.cpp)
    list(APPEND server_SRCS comm/guijobs/utilityinstallmaclitesyncextjob.h comm/guijobs/utilityinstallmaclitesyncextjob.cpp)
    list(APPEND server_SRCS comm/guijobs/utilitycheckmacospermissionsjob.h comm/guijobs/utilitycheckmacospermissionsjob.cpp)

    set_property(SOURCE comm/abstractcommserver_mac.mm APPEND_STRING PROPERTY COMPILE_FLAGS "-fobjc-arc")
    set_property(SOURCE comm/xpccommserver_mac.mm APPEND_STRING PROPERTY COMPILE_FLAGS "-fobjc-arc")
    set_property(SOURCE comm/extcommserver_mac.mm APPEND_STRING PROPERTY COMPILE_FLAGS "-fobjc-arc")
    set_property(SOURCE comm/guicommserver_mac.mm APPEND_STRING PROPERTY COMPILE_FLAGS "-fobjc-arc")

    list(APPEND server_SRCS ../../extensions/MacOSX/kDriveFinderSync/kDriveModel/NSXPCConnection+LoginItem.m)
    set_property(SOURCE ../../extensions/MacOSX/kDriveFinderSync/kDriveModel/NSXPCConnection+LoginItem.m APPEND_STRING PROPERTY COMPILE_FLAGS "-fobjc-arc")

    if(SPARKLE_FOUND)
        # Define this, we need to check in updater.cpp
        add_definitions(-DHAVE_SPARKLE)
        list(APPEND updater_SRCS updater/sparkleupdater.h updater/sparkleupdater.mm)
        set_property(SOURCE updater/sparkleupdater.mm APPEND_STRING PROPERTY COMPILE_FLAGS "-fobjc-arc")
        list(APPEND updater_DEPS ${SPARKLE_LIBRARY})

        # Sparkle.framework is installed from here because macdeployqt's CopyFramework breaks on this bundle
        # as its logic is tightly tailored around Qt6 frameworks
        install(DIRECTORY "${SPARKLE_LIBRARY}"
                DESTINATION "${KDRIVE_OSX_BUNDLE}/Contents/Frameworks" USE_SOURCE_PERMISSIONS)
    endif()
elseif(WIN32)
    list(APPEND server_SRCS navigationpanehelper.h navigationpanehelper.cpp)
    list(APPEND server_SRCS ../common/utility_win.cpp)
    list(APPEND server_SRCS comm/socketcommserver.h comm/socketcommserver.cpp)
    list(APPEND server_SRCS comm/securecontextsingleton.h comm/securecontextsingleton.cpp)
    list(APPEND server_SRCS comm/pipecommserver.h comm/pipecommserver.cpp)
    list(APPEND updater_SRCS updater/windowsupdater.h updater/windowsupdater.cpp)
else()
    list(APPEND server_SRCS comm/socketcommserver.h comm/socketcommserver.cpp)
    list(APPEND server_SRCS comm/securecontextsingleton.h comm/securecontextsingleton.cpp)
    list(APPEND server_SRCS runningprocessinfo_linux.h runningprocessinfo_linux.cpp)
    list(APPEND updater_SRCS updater/linuxupdater.h updater/linuxupdater.cpp)
endif()

set(3rdparty_SRC
    ../3rdparty/QProgressIndicator/QProgressIndicator.cpp
    ../3rdparty/qtlockedfile/qtlockedfile.cpp
    ../3rdparty/qtsingleapplication/qtlocalpeer.cpp
    ../3rdparty/qtsingleapplication/qtsingleapplication.cpp
    ../3rdparty/qtsingleapplication/qtsinglecoreapplication.cpp
)

if(WIN32)
    list(APPEND 3rdparty_SRC ../3rdparty/qtlockedfile/qtlockedfile_win.cpp )
else()
    list(APPEND 3rdparty_SRC ../3rdparty/qtlockedfile/qtlockedfile_unix.cpp)
endif()

if(WIN32)
    configure_file(
      ${CMAKE_CURRENT_SOURCE_DIR}/version.rc.in
      ${CMAKE_CURRENT_BINARY_DIR}/version.rc
      @ONLY)
    set(server_version ${CMAKE_CURRENT_BINARY_DIR}/version.rc)
endif()

set(final_src
    ${KDRIVE_RC_SRC}
    ${server_SRCS}
    ${server_version}
    ${3rdparty_SRC}
)

# Target

# add executable icon on windows and osx

# UPSTREAM our ECMAddAppIcon.cmake then require that version here
# find_package(ECM 1.7.0 REQUIRED NO_MODULE)
# list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(ECMAddAppIcon)

file(GLOB_RECURSE KDRIVE_ICONS "${theme_dir}/colored/*-${APPLICATION_ICON_NAME}-icon*")
if(APPLE)
    # Sidebar icons for macOS < 26
    # For macOS >= 26, the icon is defined by the value of CFBundleSymbolName in Info.plist
    file(GLOB_RECURSE KDRIVE_SIDEBAR_ICONS "${theme_dir}/colored/*-${APPLICATION_ICON_NAME}-sidebar*")
    message(STATUS "KDRIVE_SIDEBAR_ICONS: ${APPLICATION_ICON_NAME}: ${KDRIVE_SIDEBAR_ICONS}")
endif()
ecm_add_app_icon(final_src ICONS "${KDRIVE_ICONS}" SIDEBAR_ICONS "${KDRIVE_SIDEBAR_ICONS}" OUTFILE_BASENAME "${APPLICATION_ICON_NAME}")

if(NOT BUILD_KDRIVE_OSX_BUNDLE)
    # The Linux v4 desktop entry uses the icon installed by src/gui4/linux.
    if(NOT WIN32 AND NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND BUILD_GUI))
        file(GLOB _icons "${theme_dir}/colored/*-${APPLICATION_ICON_NAME}-icon.png")
        foreach(_file ${_icons})
            string(REPLACE "${theme_dir}/colored/" "" _res ${_file})
            string(REPLACE "-${APPLICATION_ICON_NAME}-icon.png" "" _res ${_res})
            install(FILES ${_file} RENAME ${APPLICATION_ICON_NAME}.png DESTINATION ${DATADIR}/icons/hicolor/${_res}x${_res}/apps)
        endforeach(_file)
    endif()

    # we may not add MACOSX_BUNDLE here, if not building one
    add_executable(${APPLICATION_EXECUTABLE} WIN32 mainserver.cpp ${final_src})
    if(UNIX AND NOT APPLE)
        qt_add_resources(${APPLICATION_EXECUTABLE} "linux_gui_taskbar_icon"
            PREFIX
            "/assets"
            BASE
            "${CMAKE_SOURCE_DIR}/src/gui4/linux/ui/assets"
            FILES
            "${CMAKE_SOURCE_DIR}/src/gui4/linux/ui/assets/taskbar/logo_kdrive.svg"
        )
    endif()
else()
    # we must add MACOSX_BUNDLE only if building a bundle
    add_executable(${APPLICATION_EXECUTABLE} WIN32 MACOSX_BUNDLE mainserver.cpp ${final_src})

    get_target_property(_qmake Qt6::qmake LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake}" DIRECTORY)
    execute_process(COMMAND ${_qmake} -query QT_INSTALL_TRANSLATIONS
        OUTPUT_VARIABLE QT_TRANSLATIONS_DIR
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    install(CODE "file(MAKE_DIRECTORY ${CMAKE_INSTALL_PREFIX}/${KDRIVE_OSX_BUNDLE}/Contents/Resources/en.lproj)")
endif()

if(APPLE)
    # Export the server symbols so that the VFS plugin binds the libcommonserver symbols (Vfs, VfsWorker,
    # IoHelper, ...) from the host at load time instead of embedding its own copy of the static library:
    # two copies of the same classes in one process break Qt's cross-module type identity checks on the
    # VFS worker connections (fatal in debug builds).
    target_link_options(${APPLICATION_EXECUTABLE} PRIVATE -Wl,-export_dynamic)
endif()

if(WIN32 AND TARGET "${APPLICATION_EXECUTABLE}_vfs_win")
    add_dependencies(${APPLICATION_EXECUTABLE} "${APPLICATION_EXECUTABLE}_vfs_win")
endif()

# Precompiled headers
if(UNIX AND NOT APPLE)
    set(PC_HEADER_FILES
        "$<$<COMPILE_LANGUAGE:CXX>:<gio/gio.h$<ANGLE-R>>"
)
endif()

list(APPEND PC_HEADER_FILES
    # std c++
    "$<$<COMPILE_LANGUAGE:CXX>:<fstream$<ANGLE-R>>"
    # Qt
    "$<$<COMPILE_LANGUAGE:CXX>:<qdir.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qfileinfo.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qstandardpaths.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qtimer.h$<ANGLE-R>>"
    # log4cplus
    "$<$<COMPILE_LANGUAGE:CXX>:<log4cplus/loggingmacros.h$<ANGLE-R>>"
    # kDrive
    "$<$<COMPILE_LANGUAGE:CXX>:libcommon/utility/types.h>"
    "$<$<COMPILE_LANGUAGE:CXX>:libcommon/utility/utility.h>"
    "$<$<COMPILE_LANGUAGE:CXX>:libcommonserver/log/log.h>"
    "$<$<COMPILE_LANGUAGE:CXX>:libcommonserver/utility/utility.h>"
)

target_precompile_headers(${APPLICATION_EXECUTABLE} PRIVATE ${PC_HEADER_FILES})

if(APPLE)
    set_target_properties( ${APPLICATION_EXECUTABLE} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY  ${INSTALL_OUTPUT_DIRECTORY}
        MACOSX_BUNDLE TRUE
        INSTALL_RPATH "@executable_path/../Frameworks"
    )
elseif(UNIX)
    # Linux: the application is the handler of the "kdrive" URL scheme, so the desktop environment
    # may launch it without any development environment. The installed layout must therefore resolve
    # its shared libraries on its own (e.g. an AppImage usr/lib directory).
    set_target_properties( ${APPLICATION_EXECUTABLE} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY  ${BIN_OUTPUT_DIRECTORY}
        INSTALL_RPATH "$ORIGIN;$ORIGIN/../lib"
    )
else()
    set_target_properties( ${APPLICATION_EXECUTABLE} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY  ${BIN_OUTPUT_DIRECTORY}
    )
endif()

# Includes
target_include_directories(${APPLICATION_EXECUTABLE} PRIVATE
    ${CMAKE_SOURCE_DIR}/src/3rdparty/QProgressIndicator
    ${CMAKE_SOURCE_DIR}/src/3rdparty/qtlockedfile
    ${CMAKE_SOURCE_DIR}/src/3rdparty/qtsingleapplication
    ${CMAKE_CURRENT_BINARY_DIR})

# Link
add_library(updater STATIC ${updater_SRCS})

target_include_directories(updater PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(updater
    Qt6::Network
    Poco::XML
    ${libsyncengine_NAME}
    ${updater_DEPS})

target_link_libraries(${APPLICATION_EXECUTABLE}
    Qt6::Svg
    Poco::Net
    Poco::NetSSL
    Poco::Crypto
    sentry::sentry
    updater)

if( UNIX AND NOT APPLE )
    # handle DBUS for Fdo notifications
    find_package(Qt6 COMPONENTS DBus)
    target_link_libraries(${APPLICATION_EXECUTABLE} Qt6::DBus)
    target_compile_definitions(${APPLICATION_EXECUTABLE} PRIVATE "USE_FDO_NOTIFICATIONS")

    # For migrationparams
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBSECRET IMPORTED_TARGET libsecret-1)
    target_link_libraries(${APPLICATION_EXECUTABLE} PkgConfig::LIBSECRET)
endif()

if(APPLE)
    find_library(SERVICE_MANAGEMENT_LIBRARY NAMES ServiceManagement)
    find_library(SYSTEM_EXTENSION_LIBRARY NAMES SystemExtensions)
    target_link_libraries(${APPLICATION_EXECUTABLE} ${SERVICE_MANAGEMENT_LIBRARY})
    target_link_libraries(${APPLICATION_EXECUTABLE} ${SYSTEM_EXTENSION_LIBRARY})
endif()

if(ZLIB_FOUND)
    target_link_libraries("${APPLICATION_EXECUTABLE}" ZLIB::ZLIB)
endif(ZLIB_FOUND)

# application.cpp still uses QDesktopServices::storageLocation
target_compile_definitions(${APPLICATION_EXECUTABLE} PRIVATE "QT_DISABLE_DEPRECATED_BEFORE=0")

if(KDRIVE_DEPLOY_QT_RUNTIME)
    set_target_properties(${APPLICATION_EXECUTABLE} PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
endif()

# Install
install(TARGETS ${APPLICATION_EXECUTABLE}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        BUNDLE  DESTINATION "."
)

if(NOT BUILD_KDRIVE_OSX_BUNDLE AND NOT WIN32)
    find_package(ECM 1.2.0 CONFIG)
    set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${ECM_KDE_MODULE_DIR} "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
    find_package(SharedMimeInfo)
    if(SharedMimeInfo_FOUND)
        update_xdg_mimetypes( ${DATADIR}/mime/packages )
    endif(SharedMimeInfo_FOUND)
endif()

if(BUILD_KDRIVE_OSX_BUNDLE AND NOT BUILD_LIBRARIES_ONLY)
    set(ENV_DEPLOY_LIBS_MANUALLY $ENV{DEPLOY_LIBS_MANUALLY})
    if (NOT ENV_DEPLOY_LIBS_MANUALLY OR NOT CMAKE_BUILD_TYPE MATCHES "Debug")
        set(ENV_QTDIR $ENV{QTDIR})
        set(ENV_DESTDIR $ENV{DESTDIR})

        string(CONFIGURE [[
            message(STATUS "Deploying Conan dependencies for kDrive...")
            set(LIB_DIRS "@CONAN_RUNTIME_LIB_DIRS@")
            set(FRAMEWORKS_DIR "@ENV_DESTDIR@@CMAKE_INSTALL_PREFIX@/@KDRIVE_OSX_BUNDLE@/Contents/Frameworks/")
            foreach(libdir IN LISTS LIB_DIRS)
                if(EXISTS "${libdir}")
                    file(GLOB dylibs
                        "${libdir}/*.dylib"
                    )
                    foreach(dylib IN LISTS dylibs)
                        get_filename_component(name "${dylib}" NAME)
                        message(STATUS "Copying ${name}")
                        file(COPY
                            "${dylib}"
                            DESTINATION "${FRAMEWORKS_DIR}"
                        )
                    endforeach()
                endif()
            endforeach()

            message(STATUS "Copying libzip.5.dylib")
            file(COPY
                "/usr/local/lib/libzip.5.dylib"
                "/usr/local/lib/libzip.5.5.dylib"
                DESTINATION "${FRAMEWORKS_DIR}"
            )
        ]] INSTALL_CODE @ONLY)

        install(CODE "${INSTALL_CODE}")

        install(CODE "
            message(STATUS \"Deploying (Qt) dependencies for kDrive...\")
            execute_process(COMMAND ${_qt_bin_dir}/macdeployqt ${ENV_DESTDIR}${CMAKE_INSTALL_PREFIX}/${KDRIVE_OSX_BUNDLE} -no-strip -executable=${ENV_DESTDIR}${CMAKE_INSTALL_PREFIX}/${KDRIVE_OSX_BUNDLE}/Contents/MacOS/${APPLICATION_EXECUTABLE})
            " COMPONENT RUNTIME)

        cmake_path(GET SPARKLE_LIBRARY PARENT_PATH USER_FRAMEWORK_PATH)

        install(CODE "
            message(STATUS \"Fixing library paths for kDrive...\")
            execute_process(COMMAND \"install_name_tool\" -change libxxhash.0.dylib @rpath/libxxhash.0.dylib ${ENV_DEST_DIR}${CMAKE_INSTALL_PREFIX}/${KDRIVE_OSX_BUNDLE}/Contents/MacOS/${APPLICATION_EXECUTABLE})
            execute_process(COMMAND \"install_name_tool\" -delete_rpath ${USER_FRAMEWORK_PATH} ${ENV_DESTDIR}${CMAKE_INSTALL_PREFIX}/${KDRIVE_OSX_BUNDLE}/Contents/MacOS/${APPLICATION_EXECUTABLE})
            " COMPONENT RUNTIME)
    endif()
endif()
