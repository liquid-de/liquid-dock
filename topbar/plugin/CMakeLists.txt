# C++ helpers for the top bar's QML, as the QML module org.kde.liquidshell.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets DBus Qml Quick)
find_package(KF6 6.0 REQUIRED COMPONENTS WindowSystem KIO Service Config)
find_package(LibNotificationManager REQUIRED)
find_package(Plasma 6.0 REQUIRED)

include(ECMQmlModule)
ecm_add_qml_module(liquidshellplugin URI org.kde.liquidshell GENERATE_PLUGIN_SOURCE)
target_sources(liquidshellplugin PRIVATE
    updatessource.cpp updatessource.h
    appmenu.cpp appmenu.h
    dbusmenu.cpp dbusmenu.h
    trayitems.cpp trayitems.h
    systeminfo.cpp systeminfo.h
    windowblur.cpp windowblur.h
    panelinputregion.cpp panelinputregion.h
    appearance.cpp appearance.h
    applications.cpp applications.h
    tidedropsource.cpp tidedropsource.h
    powersource.cpp powersource.h
)
target_link_libraries(liquidshellplugin PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus Qt6::Qml Qt6::Quick KF6::WindowSystem KF6::KIOGui KF6::Service KF6::ConfigCore PW::LibNotificationManager Plasma::Plasma)
ecm_finalize_qml_module(liquidshellplugin DESTINATION ${KDE_INSTALL_QMLDIR})
