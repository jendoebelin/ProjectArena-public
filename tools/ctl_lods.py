"""The controllers' lighter triangles for far away (EVERYONE'S OWN CONTROLLER, 0.3.33): app/assets_open/controllers/
<kind>_<side>.lod beside each .glb. The PC game writes each model as it reads it (--ctldump), tools/make_lods.cpp
simplifies it with the texture's seams kept, at most 2 mm off (about a pixel at 3 m). Run after a .glb changes:
    py -3.10 -I tools/ctl_lods.py build/pc/ProjectArena/ProjectArena.exe build/tools/make_lods.exe"""
import glob, os, shutil, subprocess, sys, tempfile
D = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'app', 'assets_open', 'controllers')
game, tool = (os.path.abspath(p) for p in sys.argv[1:3])
with tempfile.TemporaryDirectory() as t:
    subprocess.run([game, '--ctldump', t, '--data-dir', t], cwd=os.path.dirname(game), check=True, capture_output=True)
    ms = sorted(glob.glob(os.path.join(t, '*.mdl')))
    assert len(ms) == len(glob.glob(os.path.join(D, '*.glb'))), 'not every controller was written'
    out = subprocess.run([tool, '--ratio', '0.25', '--error', '0.002', *ms], check=True, capture_output=True, text=True).stdout
    print('\n'.join(os.path.basename(x) for x in out.splitlines()))
    for m in ms: shutil.copy(m[:-4] + '.lod', D)
