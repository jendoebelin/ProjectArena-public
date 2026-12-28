@echo off
rem tools\ctl_model_test.cpp -> build\pc\ctl_model_test.exe (pc/ctl_model_ext.cpp against a made-up SteamVR; never shipped)
setlocal
set "ROOT=%~dp0.."
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\build\pc\obj_ctltest" mkdir "%ROOT%\build\pc\obj_ctltest"
cl /nologo /std:c++17 /O2 /EHsc /W3 /MT /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%\app\src" /I"%ROOT%\third_party\openxr_aar\prefab\modules\headers\include" ^
   /Fo"%ROOT%\build\pc\obj_ctltest\\" /Fe"%ROOT%\build\pc\ctl_model_test.exe" "%ROOT%\tools\ctl_model_test.cpp" "%ROOT%\app\src\pc\ctl_model_ext.cpp" /link advapi32.lib
