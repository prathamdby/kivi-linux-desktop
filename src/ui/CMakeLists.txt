file(GLOB sources CONFIGURE_DEPENDS *.cpp *.h tray/*.cpp tray/*.h)
target_sources(kivi_core PRIVATE ${sources})
target_sources(kivi_resources PRIVATE ui.qrc qml/tray/tray.qrc)
