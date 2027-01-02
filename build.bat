@echo off
setlocal EnableExtensions EnableDelayedExpansion

::
:: Copyright (c) 2026 Dennis Lang
::
:: Build llimgshrink (Release x64) into dist\llimgshrink\
::
:: The first run downloads Qt and builds the image libraries into deps\ (needs Visual Studio
:: with its vcpkg component, CMake and Python). Nothing is installed outside this folder.
::
:: Usage:  build [single] [clean] [test]
::   single   build dist\llimgshrink.exe, one file that needs nothing else. The first time this
::            compiles Qt, which takes several minutes
::   clean    delete the earlier build first (deps\ is kept)
::   test     run the tests after building
::

set "root=%~dp0"
set "root=%root:~0,-1%"
set qtver=6.8.3
set "qt=%root%\deps\Qt\%qtver%\msvc2022_64"
set doClean=0
set doTest=0
set doSingle=0
set out=build

:_args
if "%~1"=="" goto _argsDone
if /i "%~1"=="clean" ( set doClean=1& shift & goto _args )
if /i "%~1"=="single" ( set doSingle=1& set out=build-single& shift & goto _args )
if /i "%~1"=="test"  ( set doTest=1& shift & goto _args )
echo Usage: build [single] [clean] [test]
exit /b 1
:_argsDone

pushd "%root%"
if %doClean%==1 (
    if exist %out% rmdir /s /q %out%
    if %doSingle%==0 if exist dist\llimgshrink rmdir /s /q dist\llimgshrink
)

:: ---- Visual Studio and its vcpkg
set "vs="
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%vswhere%" for /f "usebackq delims=" %%i in (`"%vswhere%" -latest -prerelease -products * -property installationPath`) do set "vs=%%i"
if exist "%vs%\VC\vcpkg\vcpkg.exe" set "VCPKG_ROOT=%vs%\VC\vcpkg"
if not exist "%VCPKG_ROOT%\vcpkg.exe" (
    echo vcpkg was not found: add the vcpkg component to Visual Studio, or set VCPKG_ROOT.
    goto _fail
)
set "cmake=cmake"
set "ctest=ctest"
if exist "%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
    set "cmake=%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    set "ctest=%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe"
)

if %doSingle%==1 goto _single

:: ---- Qt
if not exist "%qt%\bin\windeployqt.exe" (
    echo ---- Downloading Qt %qtver%
    if not exist deps\venv\Scripts\python.exe python -m venv deps\venv || goto _fail
    deps\venv\Scripts\python -m pip install -q aqtinstall || goto _fail
    deps\venv\Scripts\python -m aqt install-qt windows desktop %qtver% win64_msvc2022_64 -O deps\Qt -m qtimageformats --archives qtbase qtsvg qtimageformats || goto _fail
)

:: ---- Build
echo ---- Configure
"%cmake%" -S . -B build -A x64 "-DCMAKE_PREFIX_PATH=%qt%" ^
    "-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
    -DVCPKG_TARGET_TRIPLET=x64-windows-llimgshrink "-DVCPKG_INSTALLED_DIR=%root%\deps\vcpkg_installed" || goto _fail
echo ---- Build
"%cmake%" --build build --config Release --parallel || goto _fail

:: ---- Collect the program and the Qt files it needs
echo ---- Deploy
if not exist dist\llimgshrink mkdir dist\llimgshrink
:: A running program can be renamed but not replaced
del /q dist\llimgshrink\llimgshrink-old.exe > nul 2>&1
copy /y build\Release\llimgshrink.exe dist\llimgshrink\ > nul 2>&1 || (
    echo llimgshrink is running: restart it to use the new version
    ren dist\llimgshrink\llimgshrink.exe llimgshrink-old.exe || goto _fail
    copy /y build\Release\llimgshrink.exe dist\llimgshrink\ > nul || goto _fail
)
"%qt%\bin\windeployqt.exe" --release --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime --verbose 0 dist\llimgshrink\llimgshrink.exe || goto _fail

set "crt="
for /f "delims=" %%d in ('dir /b /s /ad "%vs%\VC\Redist\MSVC\Microsoft.VC*.CRT" 2^>nul ^| findstr /i "\\x64\\" ^| findstr /v /i "onecore debug"') do set "crt=%%d"
if defined crt ( copy /y "!crt!\*.dll" dist\llimgshrink\ > nul ) else ( echo Note: C++ runtime files not found; other PCs need the VC++ redistributable )

if %doTest%==1 (
    echo ---- Test
    set "PATH=%qt%\bin;!PATH!"
    set "QT_PLUGIN_PATH=%qt%\plugins"
    "%ctest%" --test-dir build -C Release --output-on-failure --parallel || goto _fail
)

echo ---- Done: dist\llimgshrink\llimgshrink.exe
popd
endlocal & exit /b 0

:: ---- One file: static Qt from vcpkg
:_single
:: Qt's own build has very long file names; deps\b keeps them under the Windows limit of 260
set triplet=x64-windows-llimgshrink-single
echo ---- Configure
"%cmake%" -S . -B %out% -A x64 -DSINGLE_FILE=ON ^
    "-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
    -DVCPKG_TARGET_TRIPLET=%triplet% -DVCPKG_HOST_TRIPLET=%triplet% -DVCPKG_MANIFEST_FEATURES=single-file ^
    "-DVCPKG_INSTALL_OPTIONS=--x-buildtrees-root=%root%\deps\b;--clean-buildtrees-after-build;--clean-packages-after-build" ^
    "-DVCPKG_OVERLAY_PORTS=%root%\ports-single" "-DVCPKG_INSTALLED_DIR=%root%\deps\vcpkg_installed_single" || goto _fail
:: Qt's temporary build files take several GB
if exist deps\b rmdir /s /q deps\b
echo ---- Build
"%cmake%" --build %out% --config Release --parallel || goto _fail
if not exist dist mkdir dist
copy /y %out%\Release\llimgshrink.exe dist\ > nul || ( echo Close dist\llimgshrink.exe and try again & goto _fail )
if %doTest%==1 (
    echo ---- Test
    "%ctest%" --test-dir %out% -C Release --output-on-failure --parallel || goto _fail
)
echo ---- Done: dist\llimgshrink.exe
popd
endlocal & exit /b 0

:_fail
echo Build failed
popd
endlocal & exit /b 1
