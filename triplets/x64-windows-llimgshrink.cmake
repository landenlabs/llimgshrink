# Static libraries, dynamic C runtime (same as Qt), release only.
# Use the RelWithDebInfo configuration to debug the program.
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_BUILD_TYPE release)
