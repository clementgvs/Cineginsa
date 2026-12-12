cmake_minimum_required(VERSION 3.21)

project(Cineginsa VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Quick Multimedia)

if(UNIX AND NOT APPLE)
    find_package(Qt6 6.4 REQUIRED COMPONENTS DBus)
endif()

set(APP_ICON_RESOURCE "")
if(WIN32 AND EXISTS "${CMAKE_BINARY_DIR}/app.rc")
    set(APP_ICON_RESOURCE "${CMAKE_BINARY_DIR}/app.rc")
elseif(APPLE AND EXISTS "${CMAKE_BINARY_DIR}/logo.icns")
    set(APP_ICON_RESOURCE "${CMAKE_BINARY_DIR}/logo.icns")
    set_source_files_properties("${APP_ICON_RESOURCE}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )
    set(MACOSX_BUNDLE_ICON_FILE "logo.icns")
endif()

qt_add_executable(Cineginsa
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    regie.cpp
    regie.h
    ${APP_ICON_RESOURCE}
)

qt_add_resources(Cineginsa "qml"
    PREFIX "/"
    FILES
        display.qml
        assets/logo.png
)

target_link_libraries(Cineginsa PRIVATE
    Qt6::Widgets
    Qt6::Quick
    Qt6::Multimedia
)

if(UNIX AND NOT APPLE)
    target_link_libraries(Cineginsa PRIVATE Qt6::DBus)
elseif(APPLE)
    target_link_libraries(Cineginsa PRIVATE "-framework IOKit")
endif()

set_target_properties(Cineginsa PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
)

enable_testing()
add_subdirectory(tests)

include(GNUInstallDirs)
install(TARGETS Cineginsa
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(UNIX AND NOT APPLE)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/logo.png"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
        RENAME "cineginsa.png"
    )
    file(WRITE "${CMAKE_BINARY_DIR}/Cineginsa.desktop"
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Cineginsa\n"
        "Exec=Cineginsa\n"
        "Icon=cineginsa\n"
        "Categories=AudioVideo;Utility;\n"
    )
    install(FILES "${CMAKE_BINARY_DIR}/Cineginsa.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
    )
endif()

# Configuration CPack pour générer .deb et .rpm
set(CPACK_PACKAGE_NAME "cineginsa")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Régie cinéma Cineginsa")
set(CPACK_PACKAGE_CONTACT "Cineginsa <contact@cineginsa.local>")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_RPM_PACKAGE_AUTOREQ ON)
include(CPack)
