# The top bar: a Plasma panel containment that draws everything itself (app menus, status icons,
# Control Center, clock, notifications). Shared C++ helpers live in the org.kde.liquidshell QML
# module (plugin/).
find_package(Plasma 6.0 REQUIRED)

add_subdirectory(plugin)
add_subdirectory(launcher)

plasma_add_applet(org.kde.liquidshell.topbar
    QML_SOURCES
        main.qml
        BarButton.qml
        BarIcon.qml
        AppMenuBar.qml
        StatusArea.qml
        Clock.qml
        CalendarEvents.qml
        Popup.qml
        PopupSwitch.qml
        PopupHeader.qml
        PopupSection.qml
        PopupSeparator.qml
        PopupRow.qml
        PopupSlider.qml
        PopupButton.qml
        GlassTile.qml
        NetworkButton.qml
        SoundButton.qml
        BluetoothButton.qml
        UpdatesButton.qml
        TrayButton.qml
        TideDropButton.qml
        BatteryButton.qml
        BatteryIcon.qml
        ControlCenterButton.qml
        NotificationCard.qml
    GENERATE_CONTAINMENT_CLASS
)
# The generated plugin class reads metadata.json from here.
target_include_directories(org.kde.liquidshell.topbar PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# The bar's own symbols, at icons/ next to the QML (plasma_add_applet would put them at the top).
file(GLOB topbar_icons RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS icons/*.svg)
qt_add_resources(org.kde.liquidshell.topbar topbar_icons
    PREFIX /qt/qml/plasma/applet/org/kde/liquidshell/topbar
    FILES ${topbar_icons})

# Add Panel → "Liquid Shell Top Bar".
install(DIRECTORY layout-template/
    DESTINATION ${KDE_INSTALL_DATADIR}/plasma/layout-templates/org.kde.liquidshell.topbarPanel)
