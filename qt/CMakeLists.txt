cmake_minimum_required(VERSION 3.21)
project(RemminaQtShell VERSION 0.13.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
include(CTest)
include(GNUInstallDirs)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Widgets DBus Network)

if(BUILD_TESTING)
    add_executable(sshagent-environment-test tests/sshagent_environment_test.cpp)
    target_include_directories(sshagent-environment-test PRIVATE src)
    target_link_libraries(sshagent-environment-test PRIVATE Qt6::Core)
    add_test(NAME sshagent-password-sftp-isolation COMMAND sshagent-environment-test)
endif()

qt_add_executable(remmina-qt
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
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
)

target_link_libraries(remmina-qt PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus Qt6::Network
)

set_target_properties(remmina-qt PROPERTIES
    INSTALL_RPATH ""
    INSTALL_RPATH_USE_LINK_PATH FALSE
)

set(REMMINA_KIO_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.deps-kio/usr" CACHE PATH
    "Private KF6/KIO headers used by the experimental SFTP browser")
option(WITH_KIO_SFTP "Build the Qt/KIO SFTP browser" ON)

if(WITH_KIO_SFTP AND EXISTS "${REMMINA_KIO_DEPS}/include/KF6/KIOCore/KIO/ListJob")
    find_library(KF6_KIOCORE_LIBRARY NAMES KF6KIOCore
        PATHS "${REMMINA_KIO_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
    find_library(KF6_COREADDONS_LIBRARY NAMES KF6CoreAddons
        PATHS "${REMMINA_KIO_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
    if(KF6_KIOCORE_LIBRARY AND KF6_COREADDONS_LIBRARY)
        target_sources(remmina-qt PRIVATE src/sftpsessionpage.cpp src/sftpsessionpage.h)
        target_include_directories(remmina-qt PRIVATE
            "${REMMINA_KIO_DEPS}/include/KF6/KIO"
            "${REMMINA_KIO_DEPS}/include/KF6/KIOCore"
            "${REMMINA_KIO_DEPS}/include/KF6/KCoreAddons")
        target_link_libraries(remmina-qt PRIVATE
            "${KF6_KIOCORE_LIBRARY}" "${KF6_COREADDONS_LIBRARY}")
        target_compile_definitions(remmina-qt PRIVATE REMMINA_HAVE_KIO=1)
        if(BUILD_TESTING)
            add_executable(kio-smoke-test tests/kio_smoke_test.cpp)
            target_include_directories(kio-smoke-test PRIVATE
                "${REMMINA_KIO_DEPS}/include/KF6/KIO"
                "${REMMINA_KIO_DEPS}/include/KF6/KIOCore"
                "${REMMINA_KIO_DEPS}/include/KF6/KCoreAddons")
            target_link_libraries(kio-smoke-test PRIVATE Qt6::Core Qt6::Network
                "${KF6_KIOCORE_LIBRARY}" "${KF6_COREADDONS_LIBRARY}")
            add_test(NAME kio-copy-list-smoke COMMAND kio-smoke-test)

            add_executable(sftp-auth-smoke-test
                tests/sftp_auth_smoke_test.cpp
                src/profiledocument.cpp src/profiledocument.h)
            target_include_directories(sftp-auth-smoke-test PRIVATE
                src
                "${REMMINA_KIO_DEPS}/include/KF6/KIO"
                "${REMMINA_KIO_DEPS}/include/KF6/KIOCore"
                "${REMMINA_KIO_DEPS}/include/KF6/KCoreAddons")
            target_link_libraries(sftp-auth-smoke-test PRIVATE
                Qt6::Core Qt6::Network
                "${KF6_KIOCORE_LIBRARY}" "${KF6_COREADDONS_LIBRARY}")

            add_executable(sftp-page-smoke-test
                tests/sftp_page_smoke_test.cpp
                src/sftpsessionpage.cpp src/sftpsessionpage.h
                src/profiledocument.cpp src/profiledocument.h)
            target_include_directories(sftp-page-smoke-test PRIVATE
                src
                "${REMMINA_KIO_DEPS}/include/KF6/KIO"
                "${REMMINA_KIO_DEPS}/include/KF6/KIOCore"
                "${REMMINA_KIO_DEPS}/include/KF6/KCoreAddons")
            target_link_libraries(sftp-page-smoke-test PRIVATE
                Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network
                "${KF6_KIOCORE_LIBRARY}" "${KF6_COREADDONS_LIBRARY}")
        endif()
        message(STATUS "Qt/KIO SFTP browser enabled")
    else()
        message(WARNING "KF6 KIO/CoreAddons libraries missing; SFTP browser disabled")
    endif()
else()
    message(STATUS "Qt/KIO SFTP browser disabled")
endif()

set(REMMINA_QTERMWIDGET_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.deps-terminal/usr" CACHE PATH
    "Private QTermWidget headers/runtime used by the native SSH session")
option(WITH_QTERMWIDGET "Build the native Qt SSH terminal" ON)

if(WITH_QTERMWIDGET AND EXISTS "${REMMINA_QTERMWIDGET_DEPS}/include/qtermwidget6/qtermwidget.h")
    find_library(QTERMWIDGET_LIBRARY NAMES qtermwidget6
        PATHS "${REMMINA_QTERMWIDGET_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
    if(QTERMWIDGET_LIBRARY)
        target_sources(remmina-qt PRIVATE
            src/sessionwindow.cpp src/sessionwindow.h
            src/sshsessionpage.cpp src/sshsessionpage.h)
        target_include_directories(remmina-qt PRIVATE
            "${REMMINA_QTERMWIDGET_DEPS}/include/qtermwidget6")
        target_link_libraries(remmina-qt PRIVATE "${QTERMWIDGET_LIBRARY}")
        target_compile_definitions(remmina-qt PRIVATE REMMINA_HAVE_QTERMWIDGET=1)
        set_target_properties(remmina-qt PROPERTIES INSTALL_RPATH "$ORIGIN")
        install(FILES "${REMMINA_QTERMWIDGET_DEPS}/lib/x86_64-linux-gnu/libqtermwidget6.so.2.4.0"
            DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt RENAME libqtermwidget6.so.2)
        install(DIRECTORY "${REMMINA_QTERMWIDGET_DEPS}/share/qtermwidget6/kb-layouts"
            DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt)
        install(DIRECTORY "${REMMINA_QTERMWIDGET_DEPS}/share/qtermwidget6/color-schemes"
            DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt)
        if(BUILD_TESTING)
            add_executable(sessionwindow-tab-test
                tests/sessionwindow_tab_test.cpp
                src/sessionwindow.cpp src/sessionwindow.h
                src/sshsessionpage.cpp src/sshsessionpage.h
                src/preferencesdocument.cpp src/preferencesdocument.h)
            target_include_directories(sessionwindow-tab-test PRIVATE
                src "${REMMINA_QTERMWIDGET_DEPS}/include/qtermwidget6")
            target_link_libraries(sessionwindow-tab-test PRIVATE
                Qt6::Core Qt6::Gui Qt6::Widgets "${QTERMWIDGET_LIBRARY}")
            add_test(NAME sessionwindow-groups-ssh-tabs COMMAND sessionwindow-tab-test)
            set_tests_properties(sessionwindow-groups-ssh-tabs PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

            add_executable(terminal-style-test tests/terminal_style_test.cpp)
            target_include_directories(terminal-style-test PRIVATE
                "${REMMINA_QTERMWIDGET_DEPS}/include/qtermwidget6")
            target_link_libraries(terminal-style-test PRIVATE
                Qt6::Core Qt6::Gui Qt6::Widgets "${QTERMWIDGET_LIBRARY}")
            add_test(NAME terminal-default-is-dark COMMAND terminal-style-test)
            set_tests_properties(terminal-default-is-dark PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

            add_executable(terminal-keyboard-test tests/terminal_keyboard_test.cpp)
            target_include_directories(terminal-keyboard-test PRIVATE
                "${REMMINA_QTERMWIDGET_DEPS}/include/qtermwidget6")
            target_link_libraries(terminal-keyboard-test PRIVATE
                Qt6::Core Qt6::Gui Qt6::Widgets "${QTERMWIDGET_LIBRARY}")
            add_test(NAME terminal-keyboard-semantics COMMAND terminal-keyboard-test)
            set_tests_properties(terminal-keyboard-semantics PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        endif()
        message(STATUS "Native Qt SSH terminal enabled")
    else()
        message(WARNING "QTermWidget library missing; native Qt SSH disabled")
    endif()
else()
    message(STATUS "Native Qt SSH terminal disabled")
endif()

set(REMMINA_SECRET_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../.deps-secret/usr" CACHE PATH
    "Private libsecret headers/runtime used by SSH askpass")
if(EXISTS "${REMMINA_SECRET_DEPS}/include/libsecret-1/libsecret/secret.h")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GLIB2 REQUIRED IMPORTED_TARGET glib-2.0 gio-2.0)
    find_library(REMMINA_SECRET_LIBRARY NAMES secret-1
        PATHS "${REMMINA_SECRET_DEPS}/lib/x86_64-linux-gnu" NO_DEFAULT_PATH)
    if(REMMINA_SECRET_LIBRARY)
        qt_add_executable(remmina-qt-askpass src/secretaskpass.cpp)
        target_include_directories(remmina-qt-askpass PRIVATE
            "${REMMINA_SECRET_DEPS}/include/libsecret-1")
        target_link_libraries(remmina-qt-askpass PRIVATE
            Qt6::Core Qt6::Gui Qt6::Widgets PkgConfig::GLIB2 "${REMMINA_SECRET_LIBRARY}")
        install(TARGETS remmina-qt-askpass RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt)
        message(STATUS "Remmina libsecret askpass helper enabled")
    endif()
endif()

install(TARGETS remmina-qt RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/remmina-qt)
install(FILES org.remmina.RemminaQt.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(BUILD_TESTING)
    add_executable(profiledocument-test
        tests/profiledocument_test.cpp
        src/profiledocument.cpp
        src/profiledocument.h
    )
    target_include_directories(profiledocument-test PRIVATE src)
    target_link_libraries(profiledocument-test PRIVATE Qt6::Core)
    add_test(NAME profiledocument-preserves-fields COMMAND profiledocument-test)

    add_executable(profileeditor-ui-test
        tests/profileeditor_ui_test.cpp
        src/profileeditor.cpp
        src/profileeditor.h
        src/profiledocument.cpp
        src/profiledocument.h
    )
    target_include_directories(profileeditor-ui-test PRIVATE src)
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
        src/profiledocument.cpp src/profiledocument.h
        src/profileeditor.cpp src/profileeditor.h
        src/preferencesdocument.cpp src/preferencesdocument.h
        src/preferencesdialog.cpp src/preferencesdialog.h
    )
    target_include_directories(selection-regression-test PRIVATE src)
    target_link_libraries(selection-regression-test PRIVATE
        Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus Qt6::Network)
    add_test(NAME selection-transition-does-not-crash COMMAND selection-regression-test)
    set_tests_properties(selection-transition-does-not-crash PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
