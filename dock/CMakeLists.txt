find_package(Qt6 6.8 REQUIRED COMPONENTS Gui Widgets Qml Quick QuickControls2)
find_package(KF6 REQUIRED COMPONENTS KIO Service CoreAddons Config)
find_package(PlasmaActivitiesStats REQUIRED)
find_package(LayerShellQt REQUIRED)

qt_add_executable(liquid-dock
    main.cpp
    dockbackend.cpp
    dockbackend.h
)

# The QML is compiled into the binary. /qt/qml is on Qt's default import path, so the installed
# binary finds it (in the build tree a generated qt.conf points at build files instead).
qt_add_qml_module(liquid-dock
    URI org.kde.liquiddock
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES
        qml/Main.qml
        qml/DockIcon.qml
)

target_link_libraries(liquid-dock PRIVATE
    Qt6::Gui
    Qt6::Widgets
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    KF6::KIOCore
    KF6::KIOGui
    KF6::Service
    KF6::CoreAddons
    KF6::ConfigCore
    Plasma::ActivitiesStats
    LayerShellQt::Interface
)

install(TARGETS liquid-dock ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES org.kde.liquiddock.desktop DESTINATION ${KDE_INSTALL_APPDIR})
