@echo off
setlocal
pushd "%~dp0"
if not defined RXDK_LIBS (
    echo Set RXDK_LIBS to your RXDK root and reopen the console. See INSTALL.md.
    goto failed
)
set "builder="
for /f "delims=" %%i in ('where MSBuild.exe 2^>nul') do if not defined builder set "builder=%%i"
if defined builder goto ready
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" goto missing
for /f "usebackq delims=" %%i in (`"%vswhere%" -latest -products * -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find MSBuild\**\Bin\MSBuild.exe`) do if not defined builder set "builder=%%i"
if not defined builder goto missing
:ready
"%builder%" "StrikeHD-XB.sln" /t:Rebuild /m /nologo /p:Configuration=Release /p:Platform=Win32
if errorlevel 1 goto failed
for %%F in ("Release\StrikeHD-XB.xbe" "Release\Build\StrikeHD-XB\default.xbe" "Release\XISO\StrikeHD-XB.iso") do (
    if not exist "%%~F" (
        echo Expected Xbox output missing "%%~F"
        goto failed
    )
    if %%~zF EQU 0 (
        echo Empty Xbox output "%%~F"
        goto failed
    )
)
echo HDD folder  Release\Build\StrikeHD-XB
echo Xbox ISO    Release\XISO\StrikeHD-XB.iso
popd
pause
exit /b 0
:missing
echo Open a Visual Studio Developer Command Prompt with MSBuild and C++ x86 tools.
:failed
popd
echo Build failed. Do not deploy output from an earlier build.
pause
exit /b 1
