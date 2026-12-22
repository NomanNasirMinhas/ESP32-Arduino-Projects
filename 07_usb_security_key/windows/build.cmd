@echo off
setlocal
cd /d "%~dp0"
if not defined VSCMD_VER (
  for /f "tokens=*" %%i in ('call "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do call "%%i\VC\Auxiliary\Build\vcvars64.bat"
)
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" exit /b 1
if not exist out mkdir out
pushd out
set "cc=cl /nologo /std:c++17 /EHsc /permissive- /W4 /WX /MT /O2 /GS /guard:cf /sdl /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /utf-8"
set "ln=/link /nologo /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /guard:cf /CETCOMPAT /INCREMENTAL:NO"
set "libs=bcrypt.lib crypt32.lib advapi32.lib hid.lib setupapi.lib netapi32.lib ole32.lib shell32.lib user32.lib gdi32.lib uuid.lib shlwapi.lib secur32.lib credui.lib"
%cc% /c ..\Fido.cpp ..\Hid.cpp ..\Account.cpp ..\Envelope.cpp || exit /b 1
%cc% ..\tests\FidoTest.cpp Fido.obj Envelope.obj /Fe:FidoTest.exe %ln% bcrypt.lib crypt32.lib || exit /b 1
if /i "%1"=="protocol" exit /b 0
%cc% /LD ..\Provider.cpp Fido.obj Hid.obj Account.obj Envelope.obj /Fe:NanoProvider.dll %ln% /DEF:..\Provider.def %libs% || exit /b 1
rc /nologo /fo Setup.res ..\Setup.rc || exit /b 1
%cc% ..\Setup.cpp Setup.res Fido.obj Hid.obj Account.obj Envelope.obj /Fe:NanoSetup.exe %ln% %libs% || exit /b 1
%cc% ..\tests\TileTest.cpp Envelope.obj /Fe:TileTest.exe %ln% %libs% || exit /b 1
TileTest.exe || exit /b 1
popd
