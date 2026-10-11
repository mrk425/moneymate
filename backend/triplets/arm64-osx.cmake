set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)

set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)

# The macOS 27 SDK declares pipe2(), but it doesn't exist on older macOS, so
# c-ares fails with -Werror=unguarded-availability. Make c-ares skip it.
if(PORT STREQUAL "c-ares")
    set(VCPKG_CMAKE_CONFIGURE_OPTIONS -DHAVE_PIPE2=0)
endif()
