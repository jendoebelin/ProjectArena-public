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
rem BARE HANDS on a PC (pc\pc_hands.h)
cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"%ROOT%\build\tests\test_pchands.exe" /Fo"%ROOT%\build\tests\\" "%ROOT%\app\tests\test_pchands.cpp" || exit /b 1
"%ROOT%\build\tests\test_pchands.exe" || exit /b 1
rem THE VIDEO CARD the game is on (pc\gpu_card.h)
cl /nologo /std:c++17 /O2 /EHsc /W3 /Fe"%ROOT%\build\tests\test_gpucard.exe" /Fo"%ROOT%\build\tests\\" "%ROOT%\app\tests\test_gpucard.cpp" || exit /b 1
"%ROOT%\build\tests\test_gpucard.exe" || exit /b 1
rem what hangs from a head (hair, bandana, tail, earrings): still on a still head, no jumps (the swing cut out of main.cpp)
if not exist "%ROOT%\build\tests\swing" mkdir "%ROOT%\build\tests\swing"
python -I "%ROOT%\tools\cut_swing.py" "%ROOT%\app\src\main.cpp" "%ROOT%\build\tests\swing\swing.inc" || exit /b 1
cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%\build\tests\swing" /Fe"%ROOT%\build\tests\test_swing.exe" /Fo"%ROOT%\build\tests\swing\\" "%ROOT%\app\tests\test_swing.cpp" "%ROOT%\app\src\avatar.cpp" "%ROOT%\app\src\game.cpp" || exit /b 1
"%ROOT%\build\tests\test_swing.exe" "%ROOT%\app\assets_open" || exit /b 1
rem the packed assets (0.3.28): the game's readers against the packing tools' own files and their Python copies
python -I "%ROOT%\tools\make_pack_fixtures.py" "%ROOT%\build\tests\packed" || exit /b 1
cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"%ROOT%\build\tests\test_packed.exe" /Fo"%ROOT%\build\tests\\" "%ROOT%\app\tests\test_packed.cpp" || exit /b 1
"%ROOT%\build\tests\test_packed.exe" "%ROOT%\build\tests\packed" || exit /b 1
rem the menu music as Opus (0.3.33), where its decoder has been built (tools\build_music_opus.py)
set "OPUSLIB=%ROOT%\third_party\arena_opus\pc"
if not exist "%OPUSLIB%\lib\opus.lib" echo test_music: skipped, no decoder built & goto :music_done
if not exist "%ROOT%\app\assets_music\assets\music\sc_LobbyBackground.opus" echo test_music: skipped, no track here & goto :music_done
cl /nologo /std:c++17 /O2 /EHsc /W3 /MT /D_CRT_SECURE_NO_WARNINGS /I"%OPUSLIB%\include\opus" /Fe"%ROOT%\build\tests\test_music.exe" /Fo"%ROOT%\build\tests\\" "%ROOT%\app\tests\test_music.cpp" /link "%OPUSLIB%\lib\opus.lib" || exit /b 1
"%ROOT%\build\tests\test_music.exe" "%ROOT%\app\assets_music\assets\music\sc_LobbyBackground.opus" || exit /b 1
:music_done
rem the floor's baked reflection (0.3.29, astrobleem): its shader's numbers still the court's, its cube whole
python -I "%ROOT%\tools\check_arena_reflection.py" || exit /b 1
