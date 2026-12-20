# Install only named release artifacts. Never include profiles, tests or build caches.
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release" OR NOT SQUADLINK_DEPLOY_RUNTIME)
    return()
endif()
set(_bin "$<TARGET_FILE_DIR:SquadLink>")
install(TARGETS SquadLink SquadTunnel RUNTIME DESTINATION .)
install(FILES
    "${_bin}/wireguard.dll" "${_bin}/qt.conf"
    "${_bin}/Qt6Core.dll" "${_bin}/Qt6Gui.dll" "${_bin}/Qt6Widgets.dll"
    "${_bin}/libsodium-LICENSE.txt" "${_bin}/WireGuard-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/LICENSE" "${CMAKE_SOURCE_DIR}/COPYING.EXCEPTION"
    "${CMAKE_SOURCE_DIR}/README.md"
    DESTINATION .)
install(FILES "${CMAKE_SOURCE_DIR}/docs/Server.md" "${CMAKE_SOURCE_DIR}/docs/Acceptance.md"
    "${CMAKE_SOURCE_DIR}/docs/Desktop.md" "${CMAKE_SOURCE_DIR}/docs/DesktopAcceptance.md" DESTINATION docs)
install(FILES "${_bin}/platforms/qwindows.dll" DESTINATION platforms)
install(FILES "${_bin}/imageformats/qico.dll" DESTINATION imageformats)
install(FILES "${_bin}/styles/qmodernwindowsstyle.dll" DESTINATION styles OPTIONAL)

set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ".")
include(InstallRequiredSystemLibraries)
if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    message(WARNING "MSVC Redistributable was not found. Verify CRT availability before packaging.")
endif()

set(CPACK_GENERATOR "ZIP")
set(CPACK_PACKAGE_NAME "SquadLink")
set(CPACK_PACKAGE_VENDOR "SquadLink")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "SquadLink private game network")
set(CPACK_PACKAGE_FILE_NAME "SquadLink-${PROJECT_VERSION}-win64")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "SquadLink")
set(CPACK_PACKAGE_EXECUTABLES "SquadLink" "SquadLink")
configure_file("${CMAKE_SOURCE_DIR}/LICENSE" "${CMAKE_BINARY_DIR}/License.txt" COPYONLY)
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_BINARY_DIR}/License.txt")
set(CPACK_WIX_VERSION 3)
set(CPACK_WIX_UPGRADE_GUID "2C665BA2-C44B-49AE-BC63-75C7F5E305B9")
set(CPACK_WIX_PRODUCT_ICON "${CMAKE_SOURCE_DIR}/resources/app.ico")
set(CPACK_WIX_PROGRAM_MENU_FOLDER "SquadLink")
set(CPACK_WIX_CULTURES "zh-CN")
include(CPack)
