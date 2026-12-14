cmake_minimum_required(VERSION 3.21)
project(stinger LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(MD4C REQUIRED IMPORTED_TARGET md4c>=0.6)

include(CTest)
option(STINGER_RELEASE "Build the portable public Stinger integration" OFF)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Multimedia)
if(BUILD_TESTING)
  find_package(Qt6 REQUIRED COMPONENTS Test)
  if(NOT STINGER_RELEASE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
  endif()
endif()

# Reviewed source inputs; adding a file requires an explicit build-list change.
set(stinger_sources
  src/appcontrols.cpp
  src/appcontrols.h
  src/backend.cpp
  src/backend.h
  src/capabilitycatalog.cpp
  src/capabilitycatalog.h
  src/filepicker.h
  src/images.cpp
  src/interface.cpp
  src/interfacepreferences.h
  src/interfacesound.cpp
  src/interfacesound.h
  src/jobcontrols.cpp
  src/jobcontrols.h
  src/jokercontrols.cpp
  src/jokercontrols.h
  src/jokersync.cpp
  src/jokersync.h
  src/messagemodel.cpp
  src/messagemodel.h
  src/modelfolders.cpp
  src/portalfilepicker.cpp
  src/portalfilepicker.h
  src/pranklibrary.cpp
  src/pranklibrary.h
  src/privacyguard.cpp
  src/privacyguard.h
  src/privatecontroller.cpp
  src/privatecontroller.h
  src/publiccontrols.cpp
  src/publiccontrols.h
  src/publictransport.cpp
  src/publictransport.h
  src/publicvideo.cpp
  src/qmlnetworkpolicy.h
  src/publicvideo.h
  src/replyformat.cpp
  src/replyformat.h
  src/runtimeauth.h
  src/runtimepaths.h
  src/runtimesetup.cpp
  src/runtimesetup.h
  src/skillcontrols.cpp
  src/soundboard.cpp
  src/soundboard.h
  src/theme.cpp
  src/theme.h
  src/translator.cpp
  src/translator.h
  src/windowtarget.h
  src/workcontrols.cpp
  src/workspacecontrols.cpp
  src/writingcontrols.cpp
  src/writingcontrols.h
)
add_library(stinger_core STATIC ${stinger_sources})
if(NOT STINGER_RELEASE)
  target_sources(stinger_core PRIVATE personal/legacytasks.cpp personal/profile.cpp)
endif()
target_include_directories(stinger_core PUBLIC src)
target_link_libraries(stinger_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::Multimedia PkgConfig::MD4C)
target_compile_options(stinger_core PUBLIC -Wall -Wextra)
if(STINGER_RELEASE)
  find_package(Qt6 REQUIRED COMPONENTS WebSockets)
  target_compile_definitions(stinger_core PUBLIC STINGER_RELEASE=1)
  target_link_libraries(stinger_core PUBLIC Qt6::WebSockets)
endif()

add_executable(stinger src/main.cpp src/resources.qrc)
target_link_libraries(stinger PRIVATE stinger_core)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS stinger RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(STINGER_RELEASE)
  set_target_properties(stinger PROPERTIES OUTPUT_NAME stinger)
  set(stinger_panel_dir "${CMAKE_INSTALL_LIBDIR}/hive/stinger")
  set(stinger_license_name stinger)
  install(FILES share/stinger.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
else()
  include(personal/install.cmake)
endif()
install(FILES share/stinger.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps)

install(FILES LICENSE share/OMACUT-LICENSE share/PORTAL-PROVENANCE.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/${stinger_license_name})

add_library(localstinger MODULE plugin/plugin.cpp src/resources.qrc)
target_link_libraries(localstinger PRIVATE stinger_core)
set_target_properties(localstinger PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/panel/LocalStinger")
configure_file(plugin/qmldir panel/LocalStinger/qmldir COPYONLY)
configure_file(plugin/HivePanel.qml panel/HivePanel.qml COPYONLY)
install(TARGETS localstinger LIBRARY DESTINATION ${stinger_panel_dir}/LocalStinger)
install(FILES plugin/qmldir DESTINATION ${stinger_panel_dir}/LocalStinger)
install(FILES plugin/HivePanel.qml DESTINATION ${stinger_panel_dir})



if(BUILD_TESTING AND NOT STINGER_RELEASE)
  include(personal/tests.cmake)
endif()

if(BUILD_TESTING AND STINGER_RELEASE)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME stinger_release_inputs_tests COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/release_inputs_tests.py")
  add_executable(stinger_release_transport_tests tests/release_transport_tests.cpp src/resources.qrc)
  target_link_libraries(stinger_release_transport_tests PRIVATE stinger_core Qt6::Test)
  target_compile_definitions(stinger_release_transport_tests PRIVATE STINGER_TEST_PANEL="${CMAKE_CURRENT_BINARY_DIR}/panel")
  add_dependencies(stinger_release_transport_tests localstinger)
  add_test(NAME stinger_release_transport_tests COMMAND stinger_release_transport_tests)
  set_tests_properties(stinger_release_transport_tests PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endif()
