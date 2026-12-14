cmake_minimum_required(VERSION 3.22)
# Collector - installs and updates the dmajorsound tools, fresh from GitHub. One small app for macOS and Windows.
# macOS: Universal (Apple Silicon + Intel). Must be set before project().
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
# Windows: the C++ runtime built into Collector.exe, so it runs on a PC without the Visual C++ Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(Collector VERSION 1.6.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: -DJUCE_DIR=/path/to/JUCE (default: ../juce next to this folder). The build uses the same JUCE as Ahh!.
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../juce" CACHE PATH "JUCE source folder")
add_subdirectory(${JUCE_DIR} juce EXCLUDE_FROM_ALL)

# Collector's version, shown in the footer and compared with the newest Collector release on GitHub
set(Q_VERSION_SHOWN "1.6" CACHE STRING "version as shown in the footer")

juce_add_gui_app(Collector
  PRODUCT_NAME "Collector"
  COMPANY_NAME "dmajorsound"
  COMPANY_WEBSITE "https://dmajorsound.com"
  BUNDLE_ID "com.dmajorsound.q"
  VERSION ${PROJECT_VERSION}
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/Collector_icon_1024.png"
  HARDENED_RUNTIME_ENABLED FALSE)

# Everything Collector shows is built in: fonts (SIL Open Font License, see resources/fonts/*-OFL.txt), the icons of the
# tools Collector knows today (new tools bring their icon over the network), the dmajorsound logo and a copy of tools.json
# for the moment GitHub can't be reached.
juce_add_binary_data(QData NAMESPACE QData HEADER_NAME QData.h
  SOURCES
    resources/fonts/Mulish-Regular.ttf resources/fonts/Mulish-SemiBold.ttf resources/fonts/Mulish-Bold.ttf
    resources/fonts/RedHatMono-Medium.ttf
    resources/Collector_icon.svg resources/logo.png resources/logo-dark.png
    resources/icons/ahh.png resources/icons/alfred.png resources/icons/binocular.png resources/icons/olaaf.png
    tools.json)

set(Q_SOURCES src/Main.cpp src/MainComponent.cpp src/Look.cpp src/Catalog.cpp src/Net.cpp src/Installed.cpp
              src/Runner.cpp src/SelfUpdate.cpp src/Util.cpp src/ErrorLog.cpp src/LogView.cpp)
target_sources(Collector PRIVATE ${Q_SOURCES})
target_include_directories(Collector PRIVATE src)
target_compile_definitions(Collector PRIVATE
  Q_VERSION_SHOWN="${Q_VERSION_SHOWN}" Q_VERSION_FULL="${PROJECT_VERSION}"
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_APPLICATION_NAME_STRING="Collector"
  JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}" JUCE_DISPLAY_SPLASH_SCREEN=0)
option(Q_MINIMAL_X11 "Linux: build without the Xrandr/Xinerama/Xcursor/XInput2 dev headers (tests only)" OFF)
if(UNIX AND NOT APPLE AND Q_MINIMAL_X11)
  target_compile_definitions(Collector PRIVATE JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XINPUT=0)
endif()
target_link_libraries(Collector PRIVATE QData juce::juce_gui_extra PUBLIC juce::juce_recommended_config_flags
                      juce::juce_recommended_warning_flags)
if(WIN32)
  target_link_libraries(Collector PRIVATE shell32)
endif()

# The build's self-test: downloads an installer that is already released, with exactly Collector's download code.
juce_add_console_app(q_download_test PRODUCT_NAME "q_download_test")
target_sources(q_download_test PRIVATE tests/download_test.cpp src/Net.cpp src/Util.cpp)
target_include_directories(q_download_test PRIVATE src)
target_compile_definitions(q_download_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 Q_VERSION_FULL="0.0.0")
target_link_libraries(q_download_test PRIVATE juce::juce_core juce::juce_data_structures
                      PUBLIC juce::juce_recommended_config_flags)

# Linux only (not shipped): draws Collector's window into PNG files, for checking the layout without a Mac or a PC.
if(UNIX AND NOT APPLE)
  juce_add_console_app(q_snapshot PRODUCT_NAME "q_snapshot")
  target_sources(q_snapshot PRIVATE tests/snapshot.cpp src/MainComponent.cpp src/Look.cpp src/Catalog.cpp src/Net.cpp
                 src/Installed.cpp src/Runner.cpp src/SelfUpdate.cpp src/Util.cpp src/ErrorLog.cpp src/LogView.cpp)
  target_include_directories(q_snapshot PRIVATE src)
  target_compile_definitions(q_snapshot PRIVATE
    Q_VERSION_SHOWN="${Q_VERSION_SHOWN}" Q_VERSION_FULL="${PROJECT_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XINPUT=0)
  target_link_libraries(q_snapshot PRIVATE QData juce::juce_gui_extra PUBLIC juce::juce_recommended_config_flags)

  # checks the macOS install script (syntax and a dry run with stand-ins), see tests/script_test.cpp
  juce_add_console_app(q_script_test PRODUCT_NAME "q_script_test")
  target_sources(q_script_test PRIVATE tests/script_test.cpp src/Runner.cpp src/Catalog.cpp src/Net.cpp src/Installed.cpp src/Util.cpp src/ErrorLog.cpp)
  target_include_directories(q_script_test PRIVATE src)
  target_compile_definitions(q_script_test PRIVATE Q_VERSION_FULL="0.0.0" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XINPUT=0)
  target_link_libraries(q_script_test PRIVATE QData juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags)
endif()
