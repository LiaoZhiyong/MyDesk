cmake_minimum_required(VERSION 3.16)
project(MyDesk VERSION 1.0.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt5 5.15.2 REQUIRED COMPONENTS Widgets Test)

set(MYDESK_SOURCES
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/chrome.cpp
    src/chrome.h
    src/addgroupoverlay.cpp
    src/addgroupoverlay.h
    src/confirmoverlay.cpp
    src/confirmoverlay.h
    src/settingsoverlay.cpp
    src/settingsoverlay.h
    src/applistview.cpp
    src/applistview.h
    src/appstate.cpp
    src/appstate.h
    src/icondraw.cpp
    src/icondraw.h
    src/theme.h
    src/updatemanager.cpp
    src/updatemanager.h
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/version.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h"
    @ONLY
)

if(WIN32)
    set(APP_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.ico")
    file(TO_CMAKE_PATH "${APP_ICON_PATH}" APP_ICON_NATIVE)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
    list(APPEND MYDESK_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
endif()

add_executable(MyDesk WIN32 ${MYDESK_SOURCES})
target_include_directories(MyDesk PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(MyDesk PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(MyDesk PRIVATE
    Qt5::Widgets
    user32 shell32 ole32 oleaut32 uuid shlwapi dwmapi winhttp
)

if(MSVC)
    target_compile_options(MyDesk PRIVATE /utf-8 /W3 /MP)
endif()

# Console test executable for the backend (not shipped).
add_executable(MyDeskTests
    src/tests.cpp
    src/appstate.cpp
    src/appstate.h
    src/icondraw.cpp
    src/icondraw.h
    src/updatemanager.cpp
    src/updatemanager.h
)
target_include_directories(MyDeskTests PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(MyDeskTests PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    MYDESK_SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/sample-data"
)
target_link_libraries(MyDeskTests PRIVATE Qt5::Widgets user32 shell32 ole32 oleaut32 uuid winhttp)
if(MSVC)
    target_compile_options(MyDeskTests PRIVATE /utf-8 /W3 /MP)
endif()

# Automated interaction tests for the real MainWindow / AppListView / overlay.
add_executable(MyDeskUiTests
    src/ui_tests.cpp
    src/mainwindow.cpp src/mainwindow.h
    src/chrome.cpp src/chrome.h
    src/addgroupoverlay.cpp src/addgroupoverlay.h
    src/confirmoverlay.cpp src/confirmoverlay.h
    src/settingsoverlay.cpp src/settingsoverlay.h
    src/applistview.cpp src/applistview.h
    src/appstate.cpp src/appstate.h
    src/icondraw.cpp src/icondraw.h
    src/theme.h
    src/updatemanager.cpp src/updatemanager.h
)
target_include_directories(MyDeskUiTests PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(MyDeskUiTests PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    MYDESK_SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/sample-data"
)
target_link_libraries(MyDeskUiTests PRIVATE
    Qt5::Widgets Qt5::Test
    user32 shell32 ole32 oleaut32 uuid shlwapi dwmapi winhttp
)
if(MSVC)
    target_compile_options(MyDeskUiTests PRIVATE /utf-8 /W3 /MP)
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME MyDeskTests COMMAND MyDeskTests)
    set_tests_properties(MyDeskTests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
    add_test(NAME MyDeskUiTests COMMAND MyDeskUiTests)
    set_tests_properties(MyDeskUiTests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows" TIMEOUT 180)
endif()
