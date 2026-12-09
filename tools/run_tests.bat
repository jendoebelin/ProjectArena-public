@echo off
rem Builds and runs the desktop gameplay tests with the Visual Studio 2022 toolchain.
setlocal
set ROOT=%~dp0..
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\build\tests" mkdir "%ROOT%\build\tests"
cl /nologo /std:c++17 /O2 /EHsc /W3 /Fe"%ROOT%\build\tests\test_game.exe" /Fo"%ROOT%\build\tests\\" "%ROOT%\app\tests\test_game.cpp" "%ROOT%\app\src\game.cpp" "%ROOT%\app\src\avatar.cpp" "%ROOT%\app\src\record.cpp" "%ROOT%\app\src\clip.cpp" "%ROOT%\app\src\training.cpp" "%ROOT%\app\src\effort.cpp" /link /STACK:16777216 || exit /b 1
"%ROOT%\build\tests\test_game.exe" "%ROOT%\app\assets_open\arena.col" || exit /b 1
rem the match the tests recorded (RECORD MY MATCHES): whole, and readable by the analyzer
python -I "%ROOT%\tools\analyze_play.py" --check "%TEMP%\projectarena_sample_match.par" || exit /b 1
rem AUTO ROTATION's list (the PC spectator)
cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"%ROOT%\build\tests\test_autorot.exe" /Fo"%ROOT%\build\tests\\" "%ROOT%\app\tests\test_autorot.cpp" || exit /b 1
"%ROOT%\build\tests\test_autorot.exe" || exit /b 1
rem the packed assets (0.3.28): the game's readers against the packing tools' own files and their Python copies
python -I "%ROOT%\tools\make_pack_fixtures.py" "%ROOT%\build\tests\packed" || exit /b 1
cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"%ROOT%\build\tests\test_packed.exe" /Fo"%ROOT%\build\tests\\" "%ROOT%\app\tests\test_packed.cpp" || exit /b 1
"%ROOT%\build\tests\test_packed.exe" "%ROOT%\build\tests\packed" || exit /b 1
rem the floor's baked reflection (0.3.29, astrobleem): its shader's numbers still the court's, its cube whole
python -I "%ROOT%\tools\check_arena_reflection.py" || exit /b 1
rem Quest view configuration and stereo fallback use only the OpenXR headers from the Android build
set "XR_INC=%ROOT%\third_party\openxr_aar\prefab\modules\headers\include"
if exist "%XR_INC%\openxr\openxr.h" (
    cl /nologo /std:c++17 /O2 /EHsc /W3 /I"%XR_INC%" /Fe"%ROOT%\build\tests\test_headset_views.exe" /Fo"%ROOT%\build\tests\\" "%ROOT%\app\tests\test_headset_views.cpp" || exit /b 1
    "%ROOT%\build\tests\test_headset_views.exe" || exit /b 1
) else (
    echo Skipping Quest view tests because the OpenXR SDK headers are missing.
)
