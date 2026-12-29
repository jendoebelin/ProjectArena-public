@echo off
rem Builds the PC VR version: build\pc\ProjectArena\ProjectArena.exe + assets\ (the open asset set).
rem Needs Visual Studio 2022 (C++ workload). Headers: OpenXR from third_party\openxr_aar, GLES 3 from the Android NDK.
setlocal
set ROOT=%~dp0..
set OUT=%ROOT%\build\pc\ProjectArena
set INC=%ROOT%\build\pc\include
set NDKINC=C:\Android\sdk\ndk\26.3.11579264\toolchains\llvm\prebuilt\windows-x86_64\sysroot\usr\include
set OXR=%ROOT%\third_party\openxr_aar\prefab\modules\headers\include
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%INC%\GLES3" mkdir "%INC%\GLES3"
if not exist "%INC%\KHR" mkdir "%INC%\KHR"
copy /y "%NDKINC%\GLES3\gl3.h" "%INC%\GLES3\" >nul || exit /b 1
copy /y "%NDKINC%\GLES3\gl3platform.h" "%INC%\GLES3\" >nul || exit /b 1
copy /y "%NDKINC%\KHR\khrplatform.h" "%INC%\KHR\" >nul || exit /b 1
python -I "%ROOT%\tools\write_servers_header.py" || exit /b 1
rem the sources: app\src, or PA_SRC: a release's, the public form of the source (tools\public_source.py, without
rem the private cross-play code; the owner, 2026-11-18)
if not defined PA_SRC set "PA_SRC=%ROOT%\app\src"
if not exist "%OUT%" mkdir "%OUT%"
if not exist "%ROOT%\build\pc\obj" mkdir "%ROOT%\build\pc\obj"
rem the icon (taskbar, title bar, Explorer): every build embeds app\src\pc\ProjectArena.ico
rc /nologo /fo "%ROOT%\build\pc\obj\ProjectArena.res" "%ROOT%\app\src\pc\ProjectArena.rc" || exit /b 1
set XP_SRC=
rem PA_PLAYERS=1: a build for players (make_release.sh), without the developers' own test page
set PLAYERSDEF=
if "%PA_PLAYERS%"=="1" set PLAYERSDEF=/DPA_PLAYERS_BUILD
rem THE SHIELDCASTER (0.3.33): in every PC build of the open set, as build.sh has it for Quest; PA_ASTER_QUEST_PORT=0 leaves
rem it out (to compare). Drawn whatever the controller (main.cpp roundGauntlet)
if not defined PA_ASTER_QUEST_PORT set PA_ASTER_QUEST_PORT=1
set "ASTER_DIR=%ROOT%\app\assets_aster_quest"
set ASTERDEF=
if not "%PA_ASTER_QUEST_PORT%"=="1" goto aster_done
set ASTERDEF=/DPA_ASTER_QUEST_PORT
for %%h in (left right) do if not exist "%ASTER_DIR%\aster_cuff_%%h.mdl" echo Missing caster cuff %%h& exit /b 1
for %%p in (mount_foot hinge_rocker housing lid piston_slider fixed_drawbar guide_rail wing_runner wing_sleeve wing_tongue) do for %%e in (mdl lod) do if not exist "%ASTER_DIR%\shieldcaster_%%p.%%e" echo Missing caster part %%p.%%e& exit /b 1
:aster_done
rem the menu music as Opus (0.3.33) where its decoder has been built (tools\build_music_opus.py) and the track is there;
rem else, or with PA_MUSIC=wav, as the WAV. One of the two goes in
set MUSIC_KIND=opus
set "OPUSLIB=%ROOT%\third_party\arena_opus\pc"
if "%PA_MUSIC%"=="wav" set MUSIC_KIND=wav
if not exist "%OPUSLIB%\lib\opus.lib" set MUSIC_KIND=wav
if not exist "%ROOT%\app\assets_music\assets\music\sc_LobbyBackground.opus" set MUSIC_KIND=wav
set MUSIC_CPP=
set MUSIC_LIB=
if "%MUSIC_KIND%"=="opus" set MUSIC_CPP=/DPA_MUSIC_OPUS /I"%OPUSLIB%\include\opus"
if "%MUSIC_KIND%"=="opus" set MUSIC_LIB="%OPUSLIB%\lib\opus.lib"
cl /nologo /MP6 /std:c++17 /O2 /EHsc /W3 /MT %PLAYERSDEF% %ASTERDEF% %MUSIC_CPP% /D_CRT_SECURE_NO_WARNINGS /D_WINSOCK_DEPRECATED_NO_WARNINGS /DPROJECTARENA_QUIET ^
   /I"%PA_SRC%" /I"%INC%" /I"%OXR%" /Fo"%ROOT%\build\pc\obj\\" /Fe"%OUT%\ProjectArena.exe" ^
   "%PA_SRC%\main.cpp" "%PA_SRC%\render.cpp" "%PA_SRC%\audio.cpp" "%PA_SRC%\game.cpp" ^
   "%PA_SRC%\net.cpp" "%PA_SRC%\record.cpp" "%PA_SRC%\clip.cpp" "%PA_SRC%\clip_win.cpp" "%PA_SRC%\training.cpp" "%PA_SRC%\effort.cpp" "%PA_SRC%\sound_studio.cpp" "%PA_SRC%\entitlement.cpp" %XP_SRC% "%PA_SRC%\avatar.cpp" "%PA_SRC%\gltf_model.cpp" "%PA_SRC%\live_hand.cpp" "%PA_SRC%\log.cpp" "%PA_SRC%\platform.cpp" ^
   "%PA_SRC%\pc\gl_pc.cpp" "%PA_SRC%\pc\xr_loader.cpp" "%PA_SRC%\pc\discord_rpc.cpp" "%PA_SRC%\pc\webcam.cpp" "%PA_SRC%\pc\updater.cpp" "%PA_SRC%\pc\ctl_model_ext.cpp" "%PA_SRC%\pc\gpu_card.cpp" "%ROOT%\build\pc\obj\ProjectArena.res" ^
   /link %MUSIC_LIB% /IMPLIB:"%ROOT%\build\pc\obj\ProjectArena.lib" /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup opengl32.lib user32.lib gdi32.lib ws2_32.lib ole32.lib shell32.lib advapi32.lib hid.lib setupapi.lib mfplat.lib mf.lib mfreadwrite.lib mfuuid.lib comctl32.lib winhttp.lib bcrypt.lib delayimp.lib /DELAYLOAD:mfplat.dll /DELAYLOAD:mf.dll /DELAYLOAD:mfreadwrite.dll || exit /b 1
robocopy "%ROOT%\app\assets_open" "%OUT%\assets" /MIR /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 exit /b 1
rem the casters' own files over the open set's (REGALIA's plate among them)
if "%PA_ASTER_QUEST_PORT%"=="1" robocopy "%ASTER_DIR%" "%OUT%\assets" /E /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 exit /b 1
rem the licensed music (app\assets_music: Suno, used under its terms, not CC BY), when there is any
if exist "%ROOT%\app\assets_music\assets\music\*.wav" (
  python -I "%ROOT%\tools\stage_music.py" %MUSIC_KIND% "%OUT%\assets\music" || exit /b 1
)
rem the sounds as IMA ADPCM, a quarter of their size, as the Quest build ships them (0.3.28)
python -I "%ROOT%\tools\compress_audio.py" inplace "%OUT%\assets"
if errorlevel 1 exit /b 1
rem and the models slim (0.3.28: their vertices at the precision nobody sees; model_pack.h expands them on load)
python -I "%ROOT%\tools\compress_models.py" inplace "%OUT%\assets"
if errorlevel 1 exit /b 1
copy /y "%ROOT%\LICENSE" "%OUT%\LICENSE.txt" >nul
copy /y "%ROOT%\NOTICE.txt" "%OUT%\NOTICE.txt" >nul
copy /y "%ROOT%\docs\PC_README.txt" "%OUT%\README.txt" >nul
echo built %OUT%\ProjectArena.exe
exit /b 0
