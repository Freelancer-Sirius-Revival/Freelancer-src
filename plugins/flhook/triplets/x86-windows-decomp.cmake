# x86-windows-static-md with the decomp's Release setting _ITERATOR_DEBUG_LEVEL=1 (src/Directory.Build.targets):
# the port shares std containers with the decomp's DLLs, so every library must use their layout.
set(VCPKG_TARGET_ARCHITECTURE x86)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_C_FLAGS "")
set(VCPKG_CXX_FLAGS "")
set(VCPKG_C_FLAGS_RELEASE "-D_ITERATOR_DEBUG_LEVEL=1")
set(VCPKG_CXX_FLAGS_RELEASE "-D_ITERATOR_DEBUG_LEVEL=1")
