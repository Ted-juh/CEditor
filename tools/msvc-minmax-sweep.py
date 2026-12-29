# Usage: python3 -I msvc-minmax-sweep.py <mingw-build-dir> <source-root-to-strip-from-output>
# Runs every .cpp of a MinGW build's compile_commands.json with -fsyntax-only, as MSVC sees
# <windows.h>: min and max are macros unless NOMINMAX. MinGW's libstdc++ defines NOMINMAX itself,
# so a plain MinGW build never shows C2589. The shim beside this file puts the macros back.
import json, shlex, subprocess, sys, os, concurrent.futures as cf
B, root = sys.argv[1], sys.argv[2].rstrip('/') + '/'
here = os.path.dirname(os.path.abspath(__file__))
shim = ['-I' + here + '/msvc-minmax-shim', '-include', here + '/msvc-minmax-shim/pre.h']
cc = json.load(open(os.path.join(B, 'compile_commands.json')))
def run(e):
    f = e['file']
    if not f.endswith(('.cpp', '.cc')) or '/thirdparty/' in f or '/_deps/' in f: return None
    args = shlex.split(e.get('command') or ' '.join(e['arguments']))
    out, skip = [], False
    for a in args:
        if skip: skip = False; continue
        if a in ('-o', '-MT', '-MF'): skip = True; continue
        if a == '-MD': continue
        out.append(a)
    p = subprocess.run([out[0]] + shim + out[1:] + ['-fsyntax-only'], cwd=e['directory'], capture_output=True, text=True)
    return f, [l for l in p.stderr.splitlines() if ' error: ' in l or 'fatal error' in l]
res = [r for r in cf.ThreadPoolExecutor(16).map(run, cc) if r]
bad = [(f, e) for f, e in res if e]
print(f"checked {len(res)} files, {len(bad)} with errors")
for f, e in bad:
    print('==', f.replace(root, ''), len(e))
    for l in e[:3]: print('   ', l.replace(root, '')[:220])
