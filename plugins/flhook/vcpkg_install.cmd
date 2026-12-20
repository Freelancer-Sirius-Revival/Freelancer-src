@echo off
rem Installs the third-party libraries of vcpkg.json (manifest mode) into vcpkg_installed\ beside
rem this file. Everything vcpkg writes (downloads, build trees, packages, binary cache, registry
rem cache) stays in .vcpkg\ beside this file; nothing is installed machine-wide. Uses the vcpkg
rem that Visual Studio bundles, or the one VCPKG_EXE names. Needs network access the first time.
rem FLHook.sln runs it before the first build (Directory.Build.targets).
setlocal
set "HERE=%~dp0"
set "HERE=%HERE:~0,-1%"
if "%VCPKG_EXE%"=="" (
    if not "%VSINSTALLDIR%"=="" set "VCPKG_EXE=%VSINSTALLDIR%VC\vcpkg\vcpkg.exe"
)
if "%VCPKG_EXE%"=="" set "VCPKG_EXE=%~1"
if not exist "%VCPKG_EXE%" (
    echo vcpkg_install: no vcpkg.exe found; set VCPKG_EXE or run from a Visual Studio developer prompt.
    exit /b 1
)
set "VCPKG_ROOT="
set "VCPKG_DISABLE_METRICS=1"
set "VCPKG_DEFAULT_BINARY_CACHE=%HERE%\.vcpkg\archives"
set "X_VCPKG_REGISTRIES_CACHE=%HERE%\.vcpkg\registries"
set "VCPKG_DOWNLOADS=%HERE%\.vcpkg\downloads"
rem Downloads go through Windows' curl.exe (vcpkg's own downloader fails on some GitHub
rem release hosts).
set "X_VCPKG_ASSET_SOURCES=clear;x-script,%SystemRoot%\System32\curl.exe -L --fail --silent --show-error -o {dst} {url}"
if not exist "%VCPKG_DEFAULT_BINARY_CACHE%" mkdir "%VCPKG_DEFAULT_BINARY_CACHE%"
if not exist "%X_VCPKG_REGISTRIES_CACHE%" mkdir "%X_VCPKG_REGISTRIES_CACHE%"
if not exist "%VCPKG_DOWNLOADS%" mkdir "%VCPKG_DOWNLOADS%"
pushd "%HERE%"
"%VCPKG_EXE%" install --triplet x86-windows-decomp --overlay-triplets="%HERE%\triplets" --disable-metrics ^
    --x-manifest-root="%HERE%" --x-install-root="%HERE%\vcpkg_installed" ^
    --downloads-root="%VCPKG_DOWNLOADS%" --x-buildtrees-root="%HERE%\.vcpkg\buildtrees" ^
    --x-packages-root="%HERE%\.vcpkg\packages"
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%
