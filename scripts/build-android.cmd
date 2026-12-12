@echo off
rem Local Windows build of the Android APK (release). Needs VS2022 (host compiler for JUCE's juceaide), JDK 17,
rem and the Android SDK with platform 35, NDK 27.2.12479018 and CMake 3.31.6.
rem Pass extra gradle arguments through, e.g.  scripts\build-android.cmd -PversionCode=5
setlocal

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo vswhere.exe not found. Install Visual Studio 2022 with the C++ workload. 1>&2
    exit /b 1
)
set "VSROOT="
rem 8.3 short path: no spaces or parentheses, so it survives the quoting of for /f
for %%F in ("%VSWHERE%") do set "VSWHERE_SHORT=%%~sF"
for /f "usebackq delims=" %%i in (`%VSWHERE_SHORT% -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT (
    echo Visual Studio with the C++ build tools was not found. 1>&2
    exit /b 1
)
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

if not defined JAVA_HOME set "JAVA_HOME=C:\Program Files\Microsoft\jdk-17.0.19.10-hotspot"
if not defined ANDROID_HOME set "ANDROID_HOME=%LOCALAPPDATA%\Android\Sdk"
set "PATH=%JAVA_HOME%\bin;%PATH%"

call "%~dp0..\android\gradlew.bat" -p "%~dp0..\android" assembleRelease --console=plain %*
exit /b %ERRORLEVEL%
