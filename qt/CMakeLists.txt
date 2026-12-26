cmake_minimum_required(VERSION 3.21)
project(RemminaQtShell VERSION 0.21.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
include(CTest)
include(GNUInstallDirs)

set(FLPYLINK_DISPLAY_VERSION "${PROJECT_VERSION}")
if(DEFINED ENV{FLPYLINK_PREVIEW_NUMBER} AND NOT "$ENV{FLPYLINK_PREVIEW_NUMBER}" STREQUAL "0")
    set(preview_number "$ENV{FLPYLINK_PREVIEW_NUMBER}")
    string(LENGTH "${preview_number}" preview_length)
    if(NOT preview_number MATCHES "^[1-9][0-9]*$" OR preview_length GREATER 4)
        message(FATAL_ERROR "Invalid FlpyLink preview number")
    endif()
    string(APPEND FLPYLINK_DISPLAY_VERSION "-rc.${preview_number}")
endif()

# CI packages are built from git archive, which has no .git directory. Pass
# the precise source identity in explicitly instead of stamping a build date.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND DEFINED ENV{FLPYLINK_SOURCE_COMMIT})
    set(source_commit "$ENV{FLPYLINK_SOURCE_COMMIT}")
    set(source_epoch "$ENV{SOURCE_DATE_EPOCH}")
    string(LENGTH "${source_commit}" commit_length)
    if(NOT source_commit MATCHES "^[0-9a-f]+$" OR NOT (commit_length EQUAL 40 OR commit_length EQUAL 64)
       OR NOT source_epoch MATCHES "^[0-9]+$")
        message(FATAL_ERROR "Malformed FlpyLink source revision or timestamp")
    endif()
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/flpylink-source.txt"
        "commit=${source_commit}\nsource_date_epoch=${source_epoch}\nversion=${FLPYLINK_DISPLAY_VERSION}\n")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/flpylink-source.txt"
        # Minimal Arch roots intentionally omit /usr/share/doc/* at install.
        DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt)
endif()

# Install macOS helpers beside the GUI executable, exactly as with the Linux
# libexec layout. Finder can start the bundle and both stdio MCP names work
# without wrappers which start a second Qt GUI or alter stdout.
set(FLPYLINK_HELPER_INSTALL_DIR "${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt")
if(APPLE)
    set(FLPYLINK_HELPER_INSTALL_DIR "remmina-qt.app/Contents/MacOS")
endif()
option(FLPYLINK_MACOS_DISTRIBUTION "Require every native capability when preparing a macOS DMG" OFF)
if(FLPYLINK_MACOS_DISTRIBUTION AND NOT APPLE)
    message(FATAL_ERROR "The macOS distribution must be built and tested on macOS")
endif()

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Widgets DBus Network)
find_package(PkgConfig REQUIRED)

if(BUILD_TESTING)
    add_executable(sshagent-environment-test tests/sshagent_environment_test.cpp)
    target_include_directories(sshagent-environment-test PRIVATE src)
    target_link_libraries(sshagent-environment-test PRIVATE Qt6::Core)
    add_test(NAME sshagent-password-sftp-isolation COMMAND sshagent-environment-test)
    add_executable(sshagent-private-reuse-test tests/privateagent_reuse_test.cpp
        src/privateagent.cpp src/privateagent.h)
    target_include_directories(sshagent-private-reuse-test PRIVATE src)
    target_link_libraries(sshagent-private-reuse-test PRIVATE Qt6::Core)
    add_test(NAME sshagent-private-session-reuse COMMAND sshagent-private-reuse-test)
endif()

qt_add_executable(remmina-qt
    src/main.cpp
    src/privateagent.cpp src/privateagent.h
    src/mainwindow.cpp
    src/mainwindow.h
    src/connectionapprovaldialog.cpp src/connectionapprovaldialog.h
    src/connectionrequests.cpp src/connectionrequests.h
    src/sessionactivitydialog.cpp src/sessionactivitydialog.h
    src/profiledocument.cpp
    src/profiledocument.h
    src/profileeditor.cpp
    src/profileeditor.h
    src/preferencesdocument.cpp
    src/preferencesdocument.h
    src/preferencesdialog.cpp
    src/preferencesdialog.h
    src/profilemodel.cpp
    src/profilemodel.h
    src/profiletypes.h
    src/profileconnection.cpp
    src/profileconnection.h
    src/protocolhelpers.cpp
    src/protocolhelpers.h
)

qt_add_resources(remmina-qt "flpylink_brand"
    PREFIX "/flpylink"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/branding"
    FILES branding/flpylink.png
)
target_link_libraries(remmina-qt PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus Qt6::Network
)
target_compile_definitions(remmina-qt PRIVATE REMMINA_QT_VERSION="${FLPYLINK_DISPLAY_VERSION}")

qt_add_executable(remmina-qt-mcp
    src/mcpserver.cpp src/mcpdesktop.h
    src/mcpoperations.cpp src/mcpoperations.h
    src/profiletypes.h
    src/profiledocument.cpp src/profiledocument.h
    src/profileconnection.cpp src/profileconnection.h
    src/protocolhelpers.cpp src/protocolhelpers.h
)
target_include_directories(remmina-qt-mcp PRIVATE src)
target_link_libraries(remmina-qt-mcp PRIVATE Qt6::Core Qt6::DBus)
target_compile_definitions(remmina-qt-mcp PRIVATE REMMINA_QT_VERSION="${FLPYLINK_DISPLAY_VERSION}")
if(APPLE)
    set_target_properties(remmina-qt PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "FlpyLink"
        MACOSX_BUNDLE_GUI_IDENTIFIER "uk.flpy.FlpyLink"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_ICON_FILE "FlpyLink.icns")
    set_target_properties(remmina-qt-mcp PROPERTIES MACOSX_BUNDLE FALSE)
    add_dependencies(remmina-qt remmina-qt-mcp)
    add_custom_command(TARGET remmina-qt POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:remmina-qt-mcp>" "$<TARGET_FILE_DIR:remmina-qt>")
endif()
if(BUILD_TESTING)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(mcp-desktop-test tests/mcp_desktop_test.cpp)
        target_include_directories(mcp-desktop-test PRIVATE src)
        target_link_libraries(mcp-desktop-test PRIVATE Qt6::Core)
        add_test(NAME mcp-desktop-discovery COMMAND mcp-desktop-test)
    endif()
    add_executable(connection-approval-dialog-test tests/connection_approval_dialog_test.cpp
        src/connectionapprovaldialog.cpp src/connectionapprovaldialog.h)
    target_include_directories(connection-approval-dialog-test PRIVATE src)
    target_link_libraries(connection-approval-dialog-test PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)
    add_test(NAME mcp-connection-approval-dialog COMMAND connection-approval-dialog-test)
    add_executable(connection-requests-test tests/connection_requests_test.cpp
        src/connectionapprovaldialog.cpp src/connectionapprovaldialog.h
        src/connectionrequests.cpp src/connectionrequests.h
        src/profileconnection.cpp src/profiledocument.cpp src/protocolhelpers.cpp)
    target_include_directories(connection-requests-test PRIVATE src)
    target_link_libraries(connection-requests-test PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)
    add_test(NAME mcp-connection-requests COMMAND connection-requests-test)
    find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session)
    if(DBUS_RUN_SESSION_EXECUTABLE)
        add_executable(mcp-file-tabs-test tests/mcp_file_tabs_test.cpp)
        target_link_libraries(mcp-file-tabs-test PRIVATE Qt6::Core Qt6::DBus)
        add_dependencies(mcp-file-tabs-test remmina-qt remmina-qt-mcp)
        add_test(NAME flpylink-mcp-live-file-tabs
            COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
                --config-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/isolated-wallet-bus.conf
                -- $<TARGET_FILE:mcp-file-tabs-test> --isolated-session $<TARGET_FILE:remmina-qt>)
        set_tests_properties(flpylink-mcp-live-file-tabs PROPERTIES TIMEOUT 20)
    endif()
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME remmina-mcp-stdio
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp_stdio_test.py
                    $<TARGET_FILE:remmina-qt-mcp>)
        add_test(NAME flpylink-mcp-subcommand
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp_stdio_test.py
                    $<TARGET_FILE:remmina-qt> mcp)
        add_test(NAME remmina-mcp-remote-operations
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp_remote_operations_test.py
                    $<TARGET_FILE:remmina-qt-mcp>)
        set_tests_properties(remmina-mcp-remote-operations PROPERTIES TIMEOUT 30)
    endif()
endif()

# The MCP stdio server is RemminaQt's only AI automation executable.
# Human-oriented documentation remains available with the source/package.
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../docs/MCP.md"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/remmina-qt)

set_target_properties(remmina-qt PROPERTIES
    INSTALL_RPATH ""
    INSTALL_RPATH_USE_LINK_PATH FALSE
)

set(REMMINA_KIO_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.deps-kio/usr" CACHE PATH
    "Private KF6/KIO headers used by the SFTP browser")
option(WITH_KIO_SFTP "Build the Qt/KIO SFTP browser" ON)

set(REMMINA_KIO_ENABLED FALSE)
set(REMMINA_KIO_PRIVATE FALSE)
set(REMMINA_KIO_LIBS "")
set(REMMINA_KIO_INCLUDES "")
if(WITH_KIO_SFTP)
    if(EXISTS "${REMMINA_KIO_DEPS}/include/KF6/KIOCore/KIO/ListJob")
        find_library(KF6_KIOCORE_LIBRARY NAMES KF6KIOCore
            PATHS "${REMMINA_KIO_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
        find_library(KF6_COREADDONS_LIBRARY NAMES KF6CoreAddons
            PATHS "${REMMINA_KIO_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
        if(KF6_KIOCORE_LIBRARY AND KF6_COREADDONS_LIBRARY)
            set(REMMINA_KIO_ENABLED TRUE)
            set(REMMINA_KIO_PRIVATE TRUE)
            set(REMMINA_KIO_LIBS "${KF6_KIOCORE_LIBRARY}" "${KF6_COREADDONS_LIBRARY}")
            set(REMMINA_KIO_INCLUDES
                "${REMMINA_KIO_DEPS}/include/KF6/KIO"
                "${REMMINA_KIO_DEPS}/include/KF6/KIOCore"
                "${REMMINA_KIO_DEPS}/include/KF6/KCoreAddons")
        endif()
    else()
        find_package(KF6KIO CONFIG QUIET)
        find_package(KF6CoreAddons CONFIG QUIET)
        if(TARGET KF6::KIOCore AND TARGET KF6::CoreAddons)
            set(REMMINA_KIO_ENABLED TRUE)
            set(REMMINA_KIO_LIBS KF6::KIOCore KF6::CoreAddons)
        endif()
    endif()
endif()

if(REMMINA_KIO_ENABLED)
    add_library(flpylink-text-editor STATIC
        src/remotetexteditor.cpp src/remotetexteditor.h src/draftchanges.cpp src/draftchanges.h)
    target_link_libraries(flpylink-text-editor PUBLIC Qt6::Core Qt6::Gui Qt6::Widgets)
    target_link_libraries(remmina-qt PRIVATE flpylink-text-editor)
    if(BUILD_TESTING)
        add_executable(draftchanges-test tests/draftchanges_test.cpp)
        target_include_directories(draftchanges-test PRIVATE src)
        target_link_libraries(draftchanges-test PRIVATE flpylink-text-editor)
        add_test(NAME draft-diff-hunks COMMAND draftchanges-test)
        set_tests_properties(draft-diff-hunks PROPERTIES TIMEOUT 20)
        add_executable(remotetexteditor-test tests/remotetexteditor_test.cpp)
        target_include_directories(remotetexteditor-test PRIVATE src)
        target_link_libraries(remotetexteditor-test PRIVATE flpylink-text-editor)
        add_test(NAME remote-text-editor-draft COMMAND remotetexteditor-test)
        set_tests_properties(remote-text-editor-draft PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    endif()
    target_sources(remmina-qt PRIVATE
        src/sftpsessionpage.cpp src/sftpsessionpage.h
        src/parallelsftpdownloadjob.cpp src/parallelsftpdownloadjob.h)
    if(REMMINA_KIO_INCLUDES)
        target_include_directories(remmina-qt PRIVATE ${REMMINA_KIO_INCLUDES})
    endif()
    target_link_libraries(remmina-qt PRIVATE ${REMMINA_KIO_LIBS})
    target_compile_definitions(remmina-qt PRIVATE REMMINA_HAVE_KIO=1)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # Found only through the Qt application directory. No global
        # protocol registration or replacement of the system SFTP worker.
        add_library(flpylink-sftp-auth MODULE src/sftpauthworker.cpp
            src/sftpauthworker.h src/sftpauthworker.json)
        target_link_libraries(flpylink-sftp-auth PRIVATE Qt6::Core)
        set_target_properties(flpylink-sftp-auth PROPERTIES PREFIX ""
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/kf6/kio")
        install(TARGETS flpylink-sftp-auth LIBRARY DESTINATION "${FLPYLINK_HELPER_INSTALL_DIR}/kf6/kio")
        pkg_check_modules(ROUTED_FILES REQUIRED IMPORTED_TARGET libcurl libssh)
        add_library(flpylink-routed-files MODULE src/routedfileworker.cpp src/routedfileworker.json)
        target_include_directories(flpylink-routed-files PRIVATE ${REMMINA_KIO_INCLUDES})
        target_link_libraries(flpylink-routed-files PRIVATE Qt6::Core Qt6::Network PkgConfig::ROUTED_FILES ${REMMINA_KIO_LIBS})
        set_target_properties(flpylink-routed-files PROPERTIES PREFIX ""
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/kf6/kio")
        install(TARGETS flpylink-routed-files LIBRARY DESTINATION "${FLPYLINK_HELPER_INSTALL_DIR}/kf6/kio")
        add_dependencies(remmina-qt flpylink-sftp-auth flpylink-routed-files)
        if(BUILD_TESTING)
            add_executable(sftp-auth-scope-test tests/sftp_auth_scope_test.cpp
                src/privateagent.cpp src/privateagent.h)
            target_include_directories(sftp-auth-scope-test PRIVATE src ${REMMINA_KIO_INCLUDES})
            target_link_libraries(sftp-auth-scope-test PRIVATE Qt6::Core Qt6::Network ${REMMINA_KIO_LIBS})
            add_dependencies(sftp-auth-scope-test flpylink-sftp-auth flpylink-routed-files)
            add_test(NAME sftp-separate-auth-workers COMMAND sftp-auth-scope-test)
        endif()
    endif()

    if(BUILD_TESTING)
        add_executable(kio-smoke-test tests/kio_smoke_test.cpp)
        if(REMMINA_KIO_INCLUDES)
            target_include_directories(kio-smoke-test PRIVATE ${REMMINA_KIO_INCLUDES})
        endif()
        target_link_libraries(kio-smoke-test PRIVATE Qt6::Core Qt6::Network ${REMMINA_KIO_LIBS})
        add_test(NAME kio-copy-list-smoke COMMAND kio-smoke-test)

        add_executable(sftp-auth-smoke-test
            tests/sftp_auth_smoke_test.cpp
            src/profiledocument.cpp src/profiledocument.h)
        target_include_directories(sftp-auth-smoke-test PRIVATE src)
        if(REMMINA_KIO_INCLUDES)
            target_include_directories(sftp-auth-smoke-test PRIVATE ${REMMINA_KIO_INCLUDES})
        endif()
        target_link_libraries(sftp-auth-smoke-test PRIVATE
            Qt6::Core Qt6::Network ${REMMINA_KIO_LIBS})

        add_executable(sftp-page-smoke-test
            tests/sftp_page_smoke_test.cpp
            src/sftpsessionpage.cpp src/sftpsessionpage.h
            src/parallelsftpdownloadjob.cpp src/parallelsftpdownloadjob.h
            src/profiledocument.cpp src/profiledocument.h
            src/profileconnection.cpp src/profileconnection.h
            src/protocolhelpers.cpp src/protocolhelpers.h)
        target_include_directories(sftp-page-smoke-test PRIVATE src)
        if(REMMINA_KIO_INCLUDES)
            target_include_directories(sftp-page-smoke-test PRIVATE ${REMMINA_KIO_INCLUDES})
        endif()
        target_link_libraries(sftp-page-smoke-test PRIVATE flpylink-text-editor
            Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network ${REMMINA_KIO_LIBS})

        add_executable(sftp-listing-ui-test
            tests/sftp_listing_ui_test.cpp src/privateagent.cpp src/privateagent.h
            src/sftpsessionpage.cpp src/sftpsessionpage.h
            src/parallelsftpdownloadjob.cpp src/parallelsftpdownloadjob.h
            src/profiledocument.cpp src/profiledocument.h
            src/profileconnection.cpp src/profileconnection.h
            src/protocolhelpers.cpp src/protocolhelpers.h)
        target_include_directories(sftp-listing-ui-test PRIVATE src)
        if(REMMINA_KIO_INCLUDES)
            target_include_directories(sftp-listing-ui-test PRIVATE ${REMMINA_KIO_INCLUDES})
        endif()
        target_link_libraries(sftp-listing-ui-test PRIVATE flpylink-text-editor
            Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network ${REMMINA_KIO_LIBS})
        if(TARGET flpylink-sftp-auth)
            add_dependencies(sftp-listing-ui-test flpylink-sftp-auth flpylink-routed-files)
        endif()
        add_test(NAME sftp-listing-animation-empty-cache COMMAND sftp-listing-ui-test)
        set_tests_properties(sftp-listing-animation-empty-cache PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

        add_executable(sftp-enter-smoke-test
            tests/sftp_enter_smoke_test.cpp
            src/sftpsessionpage.cpp src/sftpsessionpage.h
            src/parallelsftpdownloadjob.cpp src/parallelsftpdownloadjob.h
            src/profiledocument.cpp src/profiledocument.h
            src/profileconnection.cpp src/profileconnection.h
            src/protocolhelpers.cpp src/protocolhelpers.h)
        target_include_directories(sftp-enter-smoke-test PRIVATE src)
        if(REMMINA_KIO_INCLUDES)
            target_include_directories(sftp-enter-smoke-test PRIVATE ${REMMINA_KIO_INCLUDES})
        endif()
        target_link_libraries(sftp-enter-smoke-test PRIVATE flpylink-text-editor
            Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network ${REMMINA_KIO_LIBS})

        add_executable(remote-file-protocol-test
            tests/remote_file_protocol_test.cpp
            src/sftpsessionpage.cpp src/sftpsessionpage.h
            src/parallelsftpdownloadjob.cpp src/parallelsftpdownloadjob.h
            src/profiledocument.cpp src/profiledocument.h
            src/profileconnection.cpp src/profileconnection.h
            src/protocolhelpers.cpp src/protocolhelpers.h)
        target_include_directories(remote-file-protocol-test PRIVATE src)
        if(REMMINA_KIO_INCLUDES)
            target_include_directories(remote-file-protocol-test PRIVATE ${REMMINA_KIO_INCLUDES})
        endif()
        target_link_libraries(remote-file-protocol-test PRIVATE flpylink-text-editor
            Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network ${REMMINA_KIO_LIBS})
        add_test(NAME remote-file-sftp-only-and-ftp-modes COMMAND remote-file-protocol-test)
        set_tests_properties(remote-file-sftp-only-and-ftp-modes PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
    message(STATUS "Qt/KIO SFTP browser enabled")
else()
    message(STATUS "Qt/KIO SFTP browser disabled")
endif()

set(REMMINA_QTERMWIDGET_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.deps-terminal/usr" CACHE PATH
    "Private QTermWidget headers/runtime used by the native SSH session")
option(WITH_QTERMWIDGET "Build the native Qt SSH terminal" ON)

set(REMMINA_QTERMWIDGET_ENABLED FALSE)
set(REMMINA_QTERMWIDGET_PRIVATE FALSE)
set(REMMINA_QTERMWIDGET_LIBS "")
set(REMMINA_QTERMWIDGET_INCLUDES "")
if(WITH_QTERMWIDGET)
    if(EXISTS "${REMMINA_QTERMWIDGET_DEPS}/include/qtermwidget6/qtermwidget.h")
        find_library(QTERMWIDGET_LIBRARY NAMES qtermwidget6
            PATHS "${REMMINA_QTERMWIDGET_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
        if(QTERMWIDGET_LIBRARY)
            set(REMMINA_QTERMWIDGET_ENABLED TRUE)
            set(REMMINA_QTERMWIDGET_PRIVATE TRUE)
            set(REMMINA_QTERMWIDGET_LIBS "${QTERMWIDGET_LIBRARY}")
            set(REMMINA_QTERMWIDGET_INCLUDES "${REMMINA_QTERMWIDGET_DEPS}/include/qtermwidget6")
        endif()
    else()
        find_path(QTERMWIDGET_SYSTEM_INCLUDE qtermwidget.h PATH_SUFFIXES qtermwidget6)
        find_library(QTERMWIDGET_SYSTEM_LIBRARY NAMES qtermwidget6)
        if(QTERMWIDGET_SYSTEM_INCLUDE AND QTERMWIDGET_SYSTEM_LIBRARY)
            set(REMMINA_QTERMWIDGET_ENABLED TRUE)
            set(REMMINA_QTERMWIDGET_LIBS "${QTERMWIDGET_SYSTEM_LIBRARY}")
            set(REMMINA_QTERMWIDGET_INCLUDES "${QTERMWIDGET_SYSTEM_INCLUDE}")
        endif()
    endif()
endif()

if(REMMINA_QTERMWIDGET_ENABLED)
    add_library(flpylink-terminal-look STATIC
        src/terminalappearance.cpp src/terminalappearance.h)
    target_include_directories(flpylink-terminal-look PUBLIC src ${REMMINA_QTERMWIDGET_INCLUDES})
    target_link_libraries(flpylink-terminal-look PUBLIC
        Qt6::Core Qt6::Gui Qt6::Widgets ${REMMINA_QTERMWIDGET_LIBS})
    add_library(flpylink-ssh-workspace STATIC
        src/sshworkspace.cpp src/sshworkspace.h
        src/sshmonitor.cpp src/sshmonitor.h
        src/sshmonitorpanel.cpp src/sshmonitorpanel.h
        src/sshforwardpanel.cpp src/sshforwardpanel.h)
    target_link_libraries(flpylink-ssh-workspace PUBLIC flpylink-terminal-look Qt6::Network)
    target_sources(remmina-qt PRIVATE
        src/sessionwindow.cpp src/sessionwindow.h src/sessionmanager.h
        src/sshsessionpage.cpp src/sshsessionpage.h)
    if(REMMINA_QTERMWIDGET_INCLUDES)
        target_include_directories(remmina-qt PRIVATE ${REMMINA_QTERMWIDGET_INCLUDES})
    endif()
    target_link_libraries(remmina-qt PRIVATE flpylink-ssh-workspace)
    target_compile_definitions(remmina-qt PRIVATE REMMINA_HAVE_QTERMWIDGET=1)

    if(NOT REMMINA_QTERMWIDGET_PRIVATE AND EXISTS "/usr/share/qtermwidget6")
        file(COPY "/usr/share/qtermwidget6/kb-layouts" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
        file(COPY "/usr/share/qtermwidget6/color-schemes" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
    endif()

    if(REMMINA_QTERMWIDGET_PRIVATE)
        set_target_properties(remmina-qt PROPERTIES INSTALL_RPATH "$ORIGIN")
        install(FILES "${REMMINA_QTERMWIDGET_DEPS}/lib/x86_64-linux-gnu/libqtermwidget6.so.2.4.0"
            DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt RENAME libqtermwidget6.so.2)
        install(DIRECTORY "${REMMINA_QTERMWIDGET_DEPS}/share/qtermwidget6/kb-layouts"
            DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt)
        install(DIRECTORY "${REMMINA_QTERMWIDGET_DEPS}/share/qtermwidget6/color-schemes"
            DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt)
    endif()

    if(BUILD_TESTING)
        foreach(test IN ITEMS ssh-monitor ssh-monitor-panel ssh-forward-panel)
            string(REPLACE "-" "_" source "${test}")
            add_executable(${test}-test tests/${source}_test.cpp)
            target_link_libraries(${test}-test PRIVATE flpylink-ssh-workspace)
            add_test(NAME ${test} COMMAND ${test}-test)
            set_tests_properties(${test} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANG=C.UTF-8")
        endforeach()

        add_executable(sessionwindow-tab-test
            tests/sessionwindow_tab_test.cpp
            src/sessionwindow.cpp src/sessionwindow.h
            src/sshsessionpage.cpp src/sshsessionpage.h
            src/protocolhelpers.cpp src/protocolhelpers.h
            src/preferencesdocument.cpp src/preferencesdocument.h)
        target_include_directories(sessionwindow-tab-test PRIVATE src)
        if(REMMINA_QTERMWIDGET_INCLUDES)
            target_include_directories(sessionwindow-tab-test PRIVATE ${REMMINA_QTERMWIDGET_INCLUDES})
        endif()
        target_link_libraries(sessionwindow-tab-test PRIVATE
            Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network flpylink-ssh-workspace)
        add_test(NAME sessionwindow-groups-ssh-tabs COMMAND sessionwindow-tab-test)
        set_tests_properties(sessionwindow-groups-ssh-tabs PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

        if(REMMINA_KIO_ENABLED)
            add_executable(sessionworkspace-test
                tests/sessionworkspace_test.cpp
                src/sessionwindow.cpp src/sessionwindow.h
                src/sshsessionpage.cpp src/sshsessionpage.h
                src/sftpsessionpage.cpp src/sftpsessionpage.h
                src/parallelsftpdownloadjob.cpp src/parallelsftpdownloadjob.h
                src/profiledocument.cpp src/profiledocument.h
                src/profileconnection.cpp src/profileconnection.h
                src/protocolhelpers.cpp src/protocolhelpers.h
                src/preferencesdocument.cpp src/preferencesdocument.h)
            target_include_directories(sessionworkspace-test PRIVATE src
                ${REMMINA_QTERMWIDGET_INCLUDES} ${REMMINA_KIO_INCLUDES})
            target_compile_definitions(sessionworkspace-test PRIVATE REMMINA_HAVE_KIO=1)
            target_link_libraries(sessionworkspace-test PRIVATE flpylink-text-editor Qt6::Core Qt6::Gui
                Qt6::Widgets Qt6::Network flpylink-ssh-workspace ${REMMINA_KIO_LIBS})
            add_test(NAME sessionworkspace-ssh-files COMMAND sessionworkspace-test)
            set_tests_properties(sessionworkspace-ssh-files PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANG=C.UTF-8" TIMEOUT 20)
        endif()

        add_executable(agent-session-test
            tests/agent_session_test.cpp
            src/sshsessionpage.cpp src/sshsessionpage.h
            src/protocolhelpers.cpp src/protocolhelpers.h)
        target_include_directories(agent-session-test PRIVATE src)
        if(REMMINA_QTERMWIDGET_INCLUDES)
            target_include_directories(agent-session-test PRIVATE ${REMMINA_QTERMWIDGET_INCLUDES})
        endif()
        target_link_libraries(agent-session-test PRIVATE
            Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network flpylink-ssh-workspace)
        add_test(NAME ssh-agent-shared-session COMMAND agent-session-test)
        set_tests_properties(ssh-agent-shared-session PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANG=C.UTF-8")


        add_executable(terminal-appearance-test tests/terminal_appearance_test.cpp)
        target_link_libraries(terminal-appearance-test PRIVATE flpylink-terminal-look)
        add_test(NAME terminal-preview-isolated COMMAND terminal-appearance-test)
        set_tests_properties(terminal-preview-isolated PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANG=C.UTF-8" TIMEOUT 10)

        add_executable(terminal-style-test tests/terminal_style_test.cpp)
        if(REMMINA_QTERMWIDGET_INCLUDES)
            target_include_directories(terminal-style-test PRIVATE ${REMMINA_QTERMWIDGET_INCLUDES})
        endif()
        target_link_libraries(terminal-style-test PRIVATE
            Qt6::Core Qt6::Gui Qt6::Widgets ${REMMINA_QTERMWIDGET_LIBS})
        add_test(NAME terminal-default-is-dark COMMAND terminal-style-test)
        set_tests_properties(terminal-default-is-dark PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

        add_executable(terminal-keyboard-test tests/terminal_keyboard_test.cpp)
        if(REMMINA_QTERMWIDGET_INCLUDES)
            target_include_directories(terminal-keyboard-test PRIVATE ${REMMINA_QTERMWIDGET_INCLUDES})
        endif()
        target_link_libraries(terminal-keyboard-test PRIVATE
            Qt6::Core Qt6::Gui Qt6::Widgets ${REMMINA_QTERMWIDGET_LIBS})
        add_test(NAME terminal-keyboard-semantics COMMAND terminal-keyboard-test)
        set_tests_properties(terminal-keyboard-semantics PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
    message(STATUS "Native Qt SSH terminal enabled")
else()
    message(STATUS "Native Qt SSH terminal disabled")
endif()

set(REMMINA_FREERDP_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.deps/usr" CACHE PATH
    "Private FreeRDP 3 headers/runtime used by the native RDP session")
option(WITH_RDP "Build the native Qt RDP client" ON)

set(REMMINA_RDP_ENABLED FALSE)
if(WITH_RDP)
    if(EXISTS "${REMMINA_FREERDP_DEPS}/include/freerdp3/freerdp/freerdp.h")
        find_library(FREERDP_LIBRARY NAMES freerdp3
            PATHS "${REMMINA_FREERDP_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
        find_library(FREERDP_CLIENT_LIBRARY NAMES freerdp-client3
            PATHS "${REMMINA_FREERDP_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
        find_library(WINPR_LIBRARY NAMES winpr3
            PATHS "${REMMINA_FREERDP_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
        if(FREERDP_LIBRARY AND FREERDP_CLIENT_LIBRARY AND WINPR_LIBRARY)
            target_include_directories(remmina-qt PRIVATE
                "${REMMINA_FREERDP_DEPS}/include/freerdp3"
                "${REMMINA_FREERDP_DEPS}/include/winpr3")
            target_link_libraries(remmina-qt PRIVATE
                "${FREERDP_LIBRARY}" "${FREERDP_CLIENT_LIBRARY}" "${WINPR_LIBRARY}")
            set(REMMINA_RDP_ENABLED TRUE)
        endif()
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(FREERDP3 QUIET IMPORTED_TARGET freerdp3 freerdp-client3 winpr3)
            if(FREERDP3_FOUND)
                target_link_libraries(remmina-qt PRIVATE PkgConfig::FREERDP3)
                set(REMMINA_RDP_ENABLED TRUE)
            endif()
        endif()
    endif()
endif()

if(REMMINA_RDP_ENABLED)
    target_sources(remmina-qt PRIVATE src/rdpsessionpage.cpp src/rdpsessionpage.h)
    target_compile_definitions(remmina-qt PRIVATE REMMINA_HAVE_RDP=1)
    message(STATUS "Native Qt RDP session enabled")
else()
    message(STATUS "Native Qt RDP session disabled")
endif()

set(REMMINA_VNC_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.deps-vnc/usr" CACHE PATH
    "Private LibVNCClient headers/runtime used by the native VNC session")
option(WITH_VNC "Build the native Qt VNC client" ON)

set(REMMINA_VNC_ENABLED FALSE)
if(WITH_VNC)
    if(EXISTS "${REMMINA_VNC_DEPS}/include/x86_64-linux-gnu/rfb/rfbclient.h")
        find_library(VNC_CLIENT_LIBRARY NAMES vncclient
            PATHS "${REMMINA_VNC_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
        if(VNC_CLIENT_LIBRARY)
            target_include_directories(remmina-qt PRIVATE
                "${REMMINA_VNC_DEPS}/include"
                "${REMMINA_VNC_DEPS}/include/x86_64-linux-gnu")
            target_link_libraries(remmina-qt PRIVATE "${VNC_CLIENT_LIBRARY}")
            set(REMMINA_VNC_ENABLED TRUE)
        endif()
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(VNCCLIENT QUIET IMPORTED_TARGET libvncclient)
            if(VNCCLIENT_FOUND)
                target_link_libraries(remmina-qt PRIVATE PkgConfig::VNCCLIENT)
                set(REMMINA_VNC_ENABLED TRUE)
            endif()
        endif()
    endif()
endif()

if(REMMINA_VNC_ENABLED)
    target_sources(remmina-qt PRIVATE src/vncsessionpage.cpp src/vncsessionpage.h)
    target_compile_definitions(remmina-qt PRIVATE REMMINA_HAVE_VNC=1)
    message(STATUS "Native Qt VNC session enabled")
else()
    message(STATUS "Native Qt VNC session disabled")
endif()

set(REMMINA_SECRET_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.deps-secret/usr" CACHE PATH
    "Private libsecret headers/runtime used by SSH askpass")
set(REMMINA_SECRET_ENABLED FALSE)
set(REMMINA_SECRET_LIBS "")
set(REMMINA_SECRET_INCLUDES "")
if(APPLE)
    find_library(FLPYLINK_SECURITY_FRAMEWORK Security REQUIRED)
    find_library(FLPYLINK_COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
    set(REMMINA_SECRET_ENABLED TRUE)
    set(REMMINA_SECRET_LIBS "${FLPYLINK_SECURITY_FRAMEWORK}" "${FLPYLINK_COREFOUNDATION_FRAMEWORK}")
else()
pkg_check_modules(GLIB2 REQUIRED IMPORTED_TARGET glib-2.0 gio-2.0)
if(EXISTS "${REMMINA_SECRET_DEPS}/include/libsecret-1/libsecret/secret.h")
    find_library(REMMINA_SECRET_LIBRARY NAMES secret-1
        PATHS "${REMMINA_SECRET_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
    if(REMMINA_SECRET_LIBRARY)
        set(REMMINA_SECRET_ENABLED TRUE)
        set(REMMINA_SECRET_LIBS "${REMMINA_SECRET_LIBRARY}")
        set(REMMINA_SECRET_INCLUDES "${REMMINA_SECRET_DEPS}/include/libsecret-1")
    endif()
else()
    pkg_check_modules(SECRET QUIET IMPORTED_TARGET libsecret-1)
    if(SECRET_FOUND)
        set(REMMINA_SECRET_ENABLED TRUE)
        set(REMMINA_SECRET_LIBS PkgConfig::SECRET)
    endif()
endif()

endif()

if(REMMINA_SECRET_ENABLED)
    qt_add_executable(remmina-qt-askpass src/secretaskpass.cpp)
    if(REMMINA_SECRET_INCLUDES)
        target_include_directories(remmina-qt-askpass PRIVATE ${REMMINA_SECRET_INCLUDES})
    endif()
    target_link_libraries(remmina-qt-askpass PRIVATE
        Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus Qt6::Network ${REMMINA_SECRET_LIBS})
    if(NOT APPLE)
        target_link_libraries(remmina-qt-askpass PRIVATE PkgConfig::GLIB2)
    endif()
    set_target_properties(remmina-qt-askpass PROPERTIES MACOSX_BUNDLE FALSE)
    if(APPLE)
        add_dependencies(remmina-qt remmina-qt-askpass)
        add_custom_command(TARGET remmina-qt POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:remmina-qt-askpass>" "$<TARGET_FILE_DIR:remmina-qt>")
    endif()
    install(TARGETS remmina-qt-askpass RUNTIME DESTINATION "${FLPYLINK_HELPER_INSTALL_DIR}")
    if(APPLE)
        message(STATUS "FlpyLink Keychain askpass helper enabled")
    else()
        message(STATUS "Remmina libsecret askpass helper enabled")
    endif()
else()
    message(WARNING "libsecret development files missing; saved credential integration disabled")
endif()

if(BUILD_TESTING AND REMMINA_SECRET_ENABLED AND NOT APPLE)
    find_program(REMMINA_TEST_DBUS_RUN_SESSION dbus-run-session)
    if(REMMINA_TEST_DBUS_RUN_SESSION)
        add_executable(ssh-askpass-wallet-test tests/ssh_askpass_wallet_test.cpp)
        target_link_libraries(ssh-askpass-wallet-test PRIVATE Qt6::Core Qt6::DBus Qt6::Network)
        add_dependencies(ssh-askpass-wallet-test remmina-qt-askpass)
        add_test(NAME ssh-askpass-wallet-persistence
            COMMAND ${REMMINA_TEST_DBUS_RUN_SESSION}
                --config-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/isolated-wallet-bus.conf
                -- $<TARGET_FILE:ssh-askpass-wallet-test>
                $<TARGET_FILE:remmina-qt-askpass>)
        set_tests_properties(ssh-askpass-wallet-persistence PROPERTIES TIMEOUT 20)
    endif()
endif()

if(BUILD_TESTING AND REMMINA_KIO_ENABLED AND REMMINA_SECRET_ENABLED)
    add_executable(sftp-passphrase-loopback-test
        tests/sftp_passphrase_loopback_test.cpp
        src/sftpsessionpage.cpp src/sftpsessionpage.h
        src/parallelsftpdownloadjob.cpp src/parallelsftpdownloadjob.h
        src/profiledocument.cpp src/profiledocument.h
        src/profileconnection.cpp src/profileconnection.h
        src/protocolhelpers.cpp src/protocolhelpers.h
        src/privateagent.cpp src/privateagent.h)
    target_include_directories(sftp-passphrase-loopback-test PRIVATE src ${REMMINA_KIO_INCLUDES})
    target_link_libraries(sftp-passphrase-loopback-test PRIVATE flpylink-text-editor
        Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::DBus ${REMMINA_KIO_LIBS})
    add_dependencies(sftp-passphrase-loopback-test remmina-qt-askpass)
endif()

if(BUILD_TESTING AND REMMINA_QTERMWIDGET_ENABLED AND REMMINA_SECRET_ENABLED)
            add_executable(ssh-askpass-gui-test tests/ssh_askpass_gui_test.cpp
                src/privateagent.cpp src/privateagent.h
                src/sshsessionpage.cpp src/sshsessionpage.h
                src/protocolhelpers.cpp src/protocolhelpers.h)
            target_include_directories(ssh-askpass-gui-test PRIVATE src)
            if(REMMINA_QTERMWIDGET_INCLUDES)
                target_include_directories(ssh-askpass-gui-test PRIVATE ${REMMINA_QTERMWIDGET_INCLUDES})
            endif()
            target_link_libraries(ssh-askpass-gui-test PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets
                Qt6::Network flpylink-ssh-workspace)
            add_dependencies(ssh-askpass-gui-test remmina-qt-askpass)
            # This tests the no-saved-secret dialog, not the user's desktop wallet.
            # Don't let an installed wallet auto-activate and block the fake SSH child.
            if(DBUS_RUN_SESSION_EXECUTABLE)
                add_test(NAME ssh-askpass-in-window-dialog
                    COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
                        --config-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/isolated-wallet-bus.conf
                        -- $<TARGET_FILE:ssh-askpass-gui-test> $<TARGET_FILE:remmina-qt-askpass>)
            else()
                add_test(NAME ssh-askpass-in-window-dialog
                    COMMAND ${CMAKE_COMMAND} -E env DBUS_SESSION_BUS_ADDRESS=disabled:
                        $<TARGET_FILE:ssh-askpass-gui-test> $<TARGET_FILE:remmina-qt-askpass>)
            endif()
            set_tests_properties(ssh-askpass-in-window-dialog PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen;REMMINA_CREDENTIAL_BACKEND=kwallet" TIMEOUT 12)
endif()

if(REMMINA_RDP_ENABLED OR REMMINA_VNC_ENABLED)
    find_package(CURL REQUIRED)
    target_link_libraries(remmina-qt PRIVATE CURL::libcurl)
endif()

if(BUILD_TESTING AND REMMINA_RDP_ENABLED AND REMMINA_VNC_ENABLED)
    add_executable(remote-session-smoke-test
        tests/remote_session_smoke_test.cpp
        src/rdpsessionpage.cpp src/rdpsessionpage.h
        src/vncsessionpage.cpp src/vncsessionpage.h
        src/protocolhelpers.cpp src/protocolhelpers.h
        src/profiledocument.cpp src/profiledocument.h)
    target_include_directories(remote-session-smoke-test PRIVATE src)
    target_link_libraries(remote-session-smoke-test PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets CURL::libcurl)
    if(EXISTS "${REMMINA_FREERDP_DEPS}/include/freerdp3/freerdp/freerdp.h")
        target_include_directories(remote-session-smoke-test PRIVATE
            "${REMMINA_FREERDP_DEPS}/include/freerdp3"
            "${REMMINA_FREERDP_DEPS}/include/winpr3")
        target_link_libraries(remote-session-smoke-test PRIVATE
            "${FREERDP_LIBRARY}" "${FREERDP_CLIENT_LIBRARY}" "${WINPR_LIBRARY}")
    elseif(TARGET PkgConfig::FREERDP3)
        target_link_libraries(remote-session-smoke-test PRIVATE PkgConfig::FREERDP3)
    endif()
    if(EXISTS "${REMMINA_VNC_DEPS}/include/x86_64-linux-gnu/rfb/rfbclient.h")
        target_include_directories(remote-session-smoke-test PRIVATE
            "${REMMINA_VNC_DEPS}/include"
            "${REMMINA_VNC_DEPS}/include/x86_64-linux-gnu")
        target_link_libraries(remote-session-smoke-test PRIVATE "${VNC_CLIENT_LIBRARY}")
    elseif(TARGET PkgConfig::VNCCLIENT)
        target_link_libraries(remote-session-smoke-test PRIVATE PkgConfig::VNCCLIENT)
    endif()
endif()

if(BUILD_TESTING AND REMMINA_QTERMWIDGET_ENABLED AND Python3_Interpreter_FOUND)
    if(DBUS_RUN_SESSION_EXECUTABLE)
        add_test(NAME remmina-mcp-shared-gui-session
            COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
                    --config-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/isolated-wallet-bus.conf
                    -- ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp_gui_integration_test.py
                    $<TARGET_FILE:remmina-qt> $<TARGET_FILE:remmina-qt-mcp>)
        add_test(NAME remmina-mcp-shared-gui-session-fontless
            COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
                    --config-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/isolated-wallet-bus.conf
                    -- ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp_gui_integration_test.py
                    $<TARGET_FILE:remmina-qt> $<TARGET_FILE:remmina-qt-mcp> --fontless)
    endif()
endif()

if(FLPYLINK_MACOS_DISTRIBUTION)
    foreach(capability KIO QTERMWIDGET RDP VNC SECRET)
        if(NOT REMMINA_${capability}_ENABLED)
            message(FATAL_ERROR "Incomplete macOS distribution: ${capability} is unavailable")
        endif()
    endforeach()
endif()
install(TARGETS remmina-qt
        RUNTIME DESTINATION "${FLPYLINK_HELPER_INSTALL_DIR}" BUNDLE DESTINATION .)
install(TARGETS remmina-qt-mcp RUNTIME DESTINATION "${FLPYLINK_HELPER_INSTALL_DIR}")
if(NOT APPLE)
    install(FILES uk.flpy.FlpyLink.desktop org.remmina.RemminaQt.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES branding/flpylink.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
            RENAME uk.flpy.FlpyLink.svg)
    install(FILES branding/flpylink.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps
            RENAME uk.flpy.FlpyLink.png)
endif()

if(BUILD_TESTING)
    add_executable(profileconnection-test
        tests/profileconnection_test.cpp
        src/profiletypes.h
        src/profileconnection.cpp src/profileconnection.h
        src/profiledocument.cpp src/profiledocument.h
        src/protocolhelpers.cpp src/protocolhelpers.h)
    target_include_directories(profileconnection-test PRIVATE src)
    target_link_libraries(profileconnection-test PRIVATE Qt6::Core)
    add_test(NAME profileconnection-redacts-secrets COMMAND profileconnection-test)

    add_executable(profiledocument-test
        tests/profiledocument_test.cpp
        src/profiledocument.cpp
        src/profiledocument.h
    )
    target_include_directories(profiledocument-test PRIVATE src)
    target_link_libraries(profiledocument-test PRIVATE Qt6::Core)
    add_test(NAME profiledocument-preserves-fields COMMAND profiledocument-test)

    add_executable(sessionactivitydialog-test tests/sessionactivitydialog_test.cpp
        src/sessionactivitydialog.cpp src/sessionactivitydialog.h)
    target_include_directories(sessionactivitydialog-test PRIVATE src)
    target_link_libraries(sessionactivitydialog-test PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)
    add_test(NAME session-activity-ownership-ui COMMAND sessionactivitydialog-test)
    set_tests_properties(session-activity-ownership-ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(mcp-settings-ui-test tests/mcp_settings_ui_test.cpp
        src/preferencesdialog.cpp src/preferencesdialog.h
        src/preferencesdocument.cpp src/preferencesdocument.h
        src/profiledocument.cpp src/profiledocument.h
        src/profileconnection.cpp src/profileconnection.h
        src/protocolhelpers.cpp src/protocolhelpers.h)
    target_include_directories(mcp-settings-ui-test PRIVATE src)
    target_link_libraries(mcp-settings-ui-test PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus)
    add_test(NAME mcp-configuration-settings-ui COMMAND mcp-settings-ui-test)
    set_tests_properties(mcp-configuration-settings-ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(profileeditor-ui-test
        tests/profileeditor_ui_test.cpp
        src/profileeditor.cpp
        src/profileeditor.h
        src/profiledocument.cpp
        src/profiledocument.h
        src/protocolhelpers.cpp src/protocolhelpers.h
    )
    target_include_directories(profileeditor-ui-test PRIVATE src)
    if(REMMINA_KIO_ENABLED)
        target_compile_definitions(profileeditor-ui-test PRIVATE REMMINA_HAVE_KIO=1)
    endif()
    target_link_libraries(profileeditor-ui-test PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)
    add_test(NAME profileeditor-protocol-tabs COMMAND profileeditor-ui-test)
    set_tests_properties(profileeditor-protocol-tabs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(preferencesdocument-test
        tests/preferencesdocument_test.cpp
        src/preferencesdocument.cpp
        src/preferencesdocument.h
    )
    target_include_directories(preferencesdocument-test PRIVATE src)
    target_link_libraries(preferencesdocument-test PRIVATE Qt6::Core)
    add_test(NAME preferencesdocument-preserves-secrets COMMAND preferencesdocument-test)

    add_executable(selection-regression-test
        tests/selection_regression_test.cpp
        src/mainwindow.cpp src/mainwindow.h
        src/profilemodel.cpp src/profilemodel.h
        src/profiletypes.h
        src/profileconnection.cpp src/profileconnection.h
        src/protocolhelpers.cpp src/protocolhelpers.h
        src/profiledocument.cpp src/profiledocument.h
        src/profileeditor.cpp src/profileeditor.h
        src/preferencesdocument.cpp src/preferencesdocument.h
        src/preferencesdialog.cpp src/preferencesdialog.h
    )
    qt_add_resources(selection-regression-test "flpylink_test_brand"
        PREFIX "/flpylink"
        BASE "${CMAKE_CURRENT_SOURCE_DIR}/branding"
        FILES branding/flpylink.png
    )
    target_include_directories(selection-regression-test PRIVATE src)
    target_link_libraries(selection-regression-test PRIVATE
        Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus Qt6::Network)
    add_test(NAME selection-transition-does-not-crash COMMAND selection-regression-test)
    set_tests_properties(selection-transition-does-not-crash PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
