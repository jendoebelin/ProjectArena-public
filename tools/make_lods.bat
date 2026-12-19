@echo off
rem The avatars' lighter triangle lists for players far away (tools\make_lods.cpp): builds the tool, then writes
rem app\assets_open\<model>.lod beside every avatar part (av_*.mdl) and gauntlet (gauntlet_*.mdl). Run it again after a
rem part changes. Optional: make_lods.bat --ratio 0.25 --error 0.004
setlocal
set ROOT=%~dp0..
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%\build\tools" mkdir "%ROOT%\build\tools"
cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"%ROOT%\build\tools\make_lods.exe" /Fo"%ROOT%\build\tools\\" "%ROOT%\tools\make_lods.cpp" setargv.obj >nul || exit /b 1
rem (setargv.obj: the * in the names below expanded, as cmd leaves it to the program)
rem (and the HOPLITE suits' plate front, astrobleem's, 0.3.32: tools\hoplite_plates.cpp, run by tools\import_hoplite.py)
cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"%ROOT%\build\tools\hoplite_plates.exe" /Fo"%ROOT%\build\tools\\" "%ROOT%\tools\hoplite_plates.cpp" >nul || exit /b 1
pushd "%ROOT%\app\assets_open"
rem (the HOPLITE suits' and PTERUGES' far lists are tools\import_hoplite.py's own, made with the plates and the strips
rem in step (0.3.32): kept as they are)
if not exist "%ROOT%\build\tools\keep" mkdir "%ROOT%\build\tools\keep"
for %%f in (av_top_23*.lod av_top_24*.lod av_bottom_7*.lod) do copy /y "%%f" "%ROOT%\build\tools\keep\" >nul
"%ROOT%\build\tools\make_lods.exe" %* av_*.mdl gauntlet_*.mdl || goto done
for %%f in (av_top_23*.lod av_top_24*.lod av_bottom_7*.lod) do copy /y "%ROOT%\build\tools\keep\%%f" "%%f" >nul
rem the TENNIS SKIRT's again, as tools\build_tennis_skirt.py makes them: its cloth mapped, so no fold that turns the
rem knit over, and its seam and edges kept (0.3.29)
"%ROOT%\build\tools\make_lods.exe" %* --preserve-uv av_bottom_5_m.mdl av_bottom_5_f.mdl av_sbottom_17_5_m.mdl av_sbottom_17_5_f.mdl
:done
set RC=%ERRORLEVEL%
popd
exit /b %RC%
