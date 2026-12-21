@rem Shared MSVC x86 toolchain setup. Caller must use setlocal; variables stay in caller scope.
@rem Sets HEX_VS_ROOT and, when vcvars32 omitted the Windows SDK, repairs INCLUDE/LIB.
@rem Returns 0 on success, 1 when the toolchain is unavailable.
if "%VSCMD_ARG_TGT_ARCH%"=="x86" goto setup_sdk
set "LOCATOR=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not defined HEX_VS_ROOT if exist "%LOCATOR%" for /f "usebackq delims=" %%v in (`"%LOCATOR%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "HEX_VS_ROOT=%%v"
if not exist "%HEX_VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat" (
    echo [toolchain] set HEX_VS_ROOT to a Visual Studio installation with x86 tools
    exit /b 1
)
call "%HEX_VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat" >nul || (
    echo [toolchain] vcvars32 failed
    exit /b 1
)

:setup_sdk
@rem Some VS installs initialize only MSVC headers/libs and omit the Windows SDK.
@rem Detect this by probing crtdbg.h in INCLUDE; add the newest installed SDK when missing.
set "HEX_CRTDBG="
for %%p in ("%INCLUDE:;=" "%") do if exist %%~p\crtdbg.h set "HEX_CRTDBG=1"
if defined HEX_CRTDBG goto setup_done
set "SDK_VER="
for /d %%d in ("%ProgramFiles(x86)%\Windows Kits\10\Include\*") do set "SDK_VER=%%~nxd"
if not defined SDK_VER (
    echo [toolchain] Windows SDK not found; install Windows 10 SDK with UCRT headers
    exit /b 1
)
set "SDK_INC=%ProgramFiles(x86)%\Windows Kits\10\Include\%SDK_VER%"
set "SDK_LIB=%ProgramFiles(x86)%\Windows Kits\10\Lib\%SDK_VER%"
if not exist "%SDK_INC%\ucrt\crtdbg.h" (
    echo [toolchain] Windows SDK %SDK_VER% missing ucrt headers
    exit /b 1
)
echo [toolchain] adding Windows SDK %SDK_VER% to INCLUDE/LIB
set "INCLUDE=%INCLUDE%;%SDK_INC%\ucrt;%SDK_INC%\um;%SDK_INC%\shared"
set "LIB=%LIB%;%SDK_LIB%\ucrt\x86;%SDK_LIB%\um\x86"
set "PATH=%ProgramFiles(x86)%\Windows Kits\10\bin\%SDK_VER%\x86;%PATH%"

:setup_done
exit /b 0
