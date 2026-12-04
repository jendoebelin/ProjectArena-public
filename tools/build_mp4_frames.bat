@echo off
rem Builds tools\mp4_frames.cpp (a frame of a clip as a picture, on the PC) into build\tests\mp4_frames.exe
setlocal
set ROOT=%~dp0..
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\build\tests\mp4" mkdir "%ROOT%\build\tests\mp4"
cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"%ROOT%\build\tests\mp4_frames.exe" /Fo"%ROOT%\build\tests\mp4\\" "%ROOT%\tools\mp4_frames.cpp" mfplat.lib mfreadwrite.lib mfuuid.lib ole32.lib || exit /b 1
