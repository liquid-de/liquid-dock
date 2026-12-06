# The liquidglass KWin effect: draws the glass behind the dock and hides the dock when a
# window overlaps it. Built against KWin's internal (unstable) effect API.
find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Widgets DBus)
find_package(Wayland REQUIRED COMPONENTS Server)
find_package(epoxy REQUIRED)
find_package(Vulkan REQUIRED)
find_package(KF6 REQUIRED COMPONENTS Config CoreAddons WindowSystem)
find_package(KWin REQUIRED)

add_library(liquidglass MODULE
    main.cpp
    liquidglasseffect.cpp
    liquidglass.qrc
)
target_link_libraries(liquidglass PRIVATE KWin::kwin KF6::ConfigCore KF6::CoreAddons Qt6::Gui Qt6::DBus)

# Build output mirrors the install layout so a nested KWin can load it via QT_PLUGIN_PATH.
set_target_properties(liquidglass PROPERTIES
    PREFIX ""
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/plugins/kwin/effects/plugins)

install(TARGETS liquidglass DESTINATION ${KDE_INSTALL_PLUGINDIR}/kwin/effects/plugins)
