cmake_minimum_required(VERSION 3.21)
project(RemminaQtShell VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Widgets DBus)

qt_add_executable(remmina-qt
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/profilemodel.cpp
    src/profilemodel.h
)

target_link_libraries(remmina-qt PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus
)

install(TARGETS remmina-qt RUNTIME DESTINATION bin)
