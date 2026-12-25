file(GLOB sources CONFIGURE_DEPENDS *.cpp *.h)
target_sources(kivi_core PRIVATE ${sources})
target_sources(kivi_resources PRIVATE ui.qrc qml/welcome/welcome.qrc)
