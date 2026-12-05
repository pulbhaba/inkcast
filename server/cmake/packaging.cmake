# Installers and archives: `cmake --build --preset <preset> --target package`.
# They only put the `inkcast` CLI on the PATH; nothing runs as a service.
#   macOS:   .pkg (productbuild) installing /usr/local/bin/inkcast, and a .tar.gz
#   Linux:   .deb and .rpm installing /usr/bin/inkcast, and a .tar.gz
#   Windows: .msi (WiX .NET tool, v4 or later) adding its bin folder to the PATH, and a .zip

# productbuild only packages named components.
install(TARGETS inkcast RUNTIME DESTINATION bin COMPONENT cli)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/shape_cnn/LICENSE" DESTINATION share/doc/inkcast
        RENAME LICENSE.shape_cnn COMPONENT cli)

# WiX only reads .txt or .rtf licences.
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE" "${CMAKE_CURRENT_BINARY_DIR}/LICENSE.txt" COPYONLY)

if(APPLE)
  set(inkcast_os macos)
  set(inkcast_arch "${CMAKE_OSX_ARCHITECTURES}")
  set(CPACK_GENERATOR productbuild TGZ)
elseif(WIN32)
  set(inkcast_os windows)
  set(inkcast_arch "${CMAKE_SYSTEM_PROCESSOR}")
  set(CPACK_GENERATOR WIX ZIP)
else()
  set(inkcast_os linux)
  set(inkcast_arch "${CMAKE_SYSTEM_PROCESSOR}")
  set(CPACK_GENERATOR DEB RPM TGZ)
endif()
string(TOLOWER "${inkcast_arch}" inkcast_arch)
# The same names as the presets use: arm64 and x64.
string(REGEX REPLACE "^(aarch64|arm64)$" "arm64" inkcast_arch "${inkcast_arch}")
string(REGEX REPLACE "^(x86_64|amd64)$" "x64" inkcast_arch "${inkcast_arch}")

set(CPACK_PACKAGE_NAME inkcast)
set(CPACK_PACKAGE_VENDOR Inkcast)
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY Inkcast)
set(CPACK_PACKAGE_FILE_NAME "inkcast-${PROJECT_VERSION}-${inkcast_os}-${inkcast_arch}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_BINARY_DIR}/LICENSE.txt")
set(CPACK_STRIP_FILES ON)
# Sets the install prefix per generator: archives keep bin/ at their top.
set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/cpack_generator.cmake")

set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Inkcast maintainers")
set(CPACK_DEBIAN_PACKAGE_SECTION utils)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_RPM_PACKAGE_LICENSE AGPL-3.0-only)
set(CPACK_RPM_PACKAGE_GROUP Applications/Productivity)
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)

set(CPACK_WIX_VERSION 4)
set(CPACK_WIX_UPGRADE_GUID 9976C423-289F-4A2D-A85F-4471CC08C794)
set(CPACK_WIX_PATCH_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/wix_path.xml")

include(CPack)
cpack_add_component(cli DISPLAY_NAME "inkcast command line tool" REQUIRED)
