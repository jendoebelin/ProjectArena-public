@echo off
rem tools\ctl_model_probe.cpp -> build\pc\ctl_model_probe.exe (a look at SteamVR's controller models; never shipped)
setlocal
set "ROOT=%~dp0.."
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\build\pc\obj_probe" mkdir "%ROOT%\build\pc\obj_probe"
cl /nologo /std:c++17 /O2 /EHsc /W3 /MT /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%\app\src" /I"%ROOT%\third_party\openxr_aar\prefab\modules\headers\include" ^
   /Fo"%ROOT%\build\pc\obj_probe\\" /Fe"%ROOT%\build\pc\ctl_model_probe.exe" "%ROOT%\tools\ctl_model_probe.cpp" "%ROOT%\app\src\pc\xr_loader.cpp" "%ROOT%\app\src\pc\ctl_model_ext.cpp" /link advapi32.lib
