@echo off
rem A PRACTICE MATCH, to listen to: builds app\tests\mix_demo.cpp and renders about 30 s against a bot (the game's own
rem sounds at the levels it plays them at your ears) to build\mix_demo\: as the game has it now, and with each ball
rem sound (flight_sound.h) and the shield break and a strike on you turned down. Usage: tools\run_mix_demo.bat
setlocal
set ROOT=%~dp0..
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\build\mix_demo" mkdir "%ROOT%\build\mix_demo"
cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"%ROOT%\build\mix_demo\mix_demo.exe" /Fo"%ROOT%\build\mix_demo\\" "%ROOT%\app\tests\mix_demo.cpp" >nul || exit /b 1
set A=%ROOT%\app\assets_open\audio
set M=%ROOT%\app\assets_music\assets\music
set X="%ROOT%\build\mix_demo\mix_demo.exe"
%X% "%ROOT%\build\mix_demo\1_now.wav" "%A%" "%M%" 2 1 1 1 1 || exit /b 1
%X% "%ROOT%\build\mix_demo\2_shield_and_strike_down_ball_B.wav" "%A%" "%M%" 2 0.5 0.5 1 1 || exit /b 1
%X% "%ROOT%\build\mix_demo\3_ball_D_quieter_air.wav" "%A%" "%M%" 4 0.5 0.5 1 1 || exit /b 1
%X% "%ROOT%\build\mix_demo\4_ball_E_thin_air.wav" "%A%" "%M%" 5 0.5 0.5 1 1 || exit /b 1
%X% "%ROOT%\build\mix_demo\5_ball_F_spinning_ball.wav" "%A%" "%M%" 6 0.5 0.5 1 1 || exit /b 1
%X% "%ROOT%\build\mix_demo\6_ball_G_late_swish.wav" "%A%" "%M%" 7 0.5 0.5 1 1 || exit /b 1
rem (the owner, 2026-11-28, of 2: "6db quieter wasn't quiet enough"): the whole shield (its block and break) and a strike on
rem you 10, 14 and 18 dB down, the ball sound as now
%X% "%ROOT%\build\mix_demo\7_shield_and_strike_10dB_down.wav" "%A%" "%M%" 2 0.316 0.316 0.316 1 || exit /b 1
%X% "%ROOT%\build\mix_demo\8_shield_and_strike_14dB_down.wav" "%A%" "%M%" 2 0.2 0.2 0.2 1 || exit /b 1
%X% "%ROOT%\build\mix_demo\9_shield_and_strike_18dB_down.wav" "%A%" "%M%" 2 0.126 0.126 0.126 1 || exit /b 1
rem (the owner, 2026-11-28: "i liked late swish and let's try it in headset at 16db down"; then "my ball throwing sound
rem was too loud now"; then a ball's sounds alike, whoever's, 6 dB from your end to the far end): the game as it has them now
%X% "%ROOT%\build\mix_demo\10_as_the_game_has_it.wav" "%A%" "%M%" || exit /b 1
rem (2026-11-28, the owner's recording of another game: its sounds deep, ours bright; "yes" to hearing ours warmer): the
rem game as it has them now, its sounds turned 6 and 10 dB down above about 2 kHz
%X% "%ROOT%\build\mix_demo\11_warmer_6dB.wav" "%A%" "%M%" --shelf -6 || exit /b 1
%X% "%ROOT%\build\mix_demo\12_warmer_10dB.wav" "%A%" "%M%" --shelf -10 || exit /b 1
