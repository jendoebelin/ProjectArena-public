"""The hanging hair's, bandana's and earrings' swing cut out of app/src/main.cpp for its test (app/tests/test_swing.cpp):
  python -I tools/cut_swing.py app/src/main.cpp OUT.inc
Fails too if a frame's drawing passes would step it by the live clock again (the owner, 2026-12-28: everything that hangs
jumped about, even with the head still)."""
import re
import sys

src = open(sys.argv[1], encoding='utf-8').read().replace('\r\n', '\n')


def cut(a, b):
    i = src.index(a)
    return src[i:src.index(b, i)]


calls = [c for c in re.findall(r'swingBones\(([^;{]*)\);', src)]
if not any('rigTime' in c for c in calls) or any('nowSeconds' in c for c in calls):   # (the picture tool's own has set times)
    sys.exit('swingBones must be stepped by the frame\'s own time (rigTime) wherever it is called: %s' % calls)
structs = cut('    struct SwingChain {', '\n    struct SwingState') + '\n' + re.search(r'    struct SwingState .*', src).group(0)
load = cut('static void loadSwing(App& a', '\n}\n') + '\n}\n'
fns = cut('struct SwingBody {', '// Hair under this avatar')
open(sys.argv[2], 'w', encoding='utf-8', newline='\n').write(
    'struct App {\n' + structs + '\n    std::map<std::string, SwingRig> swingRigs; std::map<int64_t, SwingState> swings;\n};\n' + load + fns)
