#!/bin/sh
# Full native test: run.sh WORKDIR   (needs python3 + numpy; build first with make)
set -e; T=$(cd "$(dirname "$0")" && pwd); W=$1; C=$T/../build/convert_test; rm -rf "$W/a" "$W/b" "$W/c" "$W/h"; mkdir -p "$W"
ok() { echo "ok: $1"; }
python3 "$T/fixtures.py" "$W/a" raw & python3 "$T/fixtures.py" "$W/b" raw --v1 & wait
$C "$W/a" | grep -q applied; python3 "$T/check.py" "$W/a" | tail -1; $C "$W/a" | grep -q "up to date"; ok "VRM 0.x, cached relaunch"
$C "$W/b" | grep -q applied; python3 "$T/check.py" "$W/b" | tail -1; cmp "$W/a/data/pl/pl0000.dtt" "$W/b/data/pl/pl0000.dtt"; ok "VRM 1.0 gives the same model"
python3 "$T/fixtures.py" "$W/h" raw --hairy; $C "$W/h" | grep -q applied; python3 "$T/check.py" "$W/h" | tail -3; grep -q "26 of 26 hair strands simulated" "$W/h/VRoid/log.txt"; ok "more hair strands than 2B has chains"
mkdir "$W/a/off"; mv "$W/a/VRoid/Avatar.vrm" "$W/a/off/"; $C "$W/a" | grep -q restored; test -z "$(ls "$W/a/data/pl")"; ok "removing the avatar restores 2B"
echo othermod > "$W/a/data/pl/pl0000.dtt"; cp "$W/a/off/Avatar.vrm" "$W/a/VRoid/"; $C "$W/a" | grep -q applied; test -f "$W/a/data/pl/pl0000.dtt.before-vroid"
grep -q 'hair strands simulated, skirt simulated' "$W/a/VRoid/log.txt"; echo 'physics = 0' > "$W/a/VRoid/settings.ini"; $C "$W/a" | grep -q applied; grep -q '0 of 2 hair strands simulated, skirt follows' "$W/a/VRoid/log.txt"; ok "physics on by default, can be switched off"
printf 'height = 1.1\ntexture_size = 256\n' > "$W/a/VRoid/settings.ini"; $C "$W/a" | grep -q applied; grep -q "avatar 1.84" "$W/a/VRoid/log.txt"; ok "settings trigger a rebuild"
rm "$W/a/VRoid/Avatar.vrm"; $C "$W/a" | grep -q restored; grep -q othermod "$W/a/data/pl/pl0000.dtt"; test "$(ls "$W/a/data/pl" | wc -l)" = 1; ok "another mod's files come back untouched"
python3 - "$W" "$C" <<'P'
import sys,subprocess,random,os,shutil
from concurrent.futures import ThreadPoolExecutor
W,C=sys.argv[1:]; good=open(W+'/a/off/Avatar.vrm','rb').read(); cpk=open(W+'/b/data/data006.cpk','rb').read()
def one(i):
    r=random.Random(i); d=f'{W}/c/{i}'; os.makedirs(d+'/data'); os.makedirs(d+'/VRoid'); v,c=bytearray(good),bytearray(cpk)
    t=v if i%2 else c
    if i%10==1: t=v=v[:r.randrange(len(v))]
    else:
        for _ in range(r.choice((1,5,60))): t[r.randrange(min(len(t),r.choice((3000,40000,10**9))))]=r.randrange(256)
    open(d+'/VRoid/x.vrm','wb').write(v); open(d+'/data/data006.cpk','wb').write(c); p=subprocess.run([C,d],capture_output=True,text=True,timeout=120); bad=p.returncode not in(0,1) or 'Sanitizer' in p.stderr or 'runtime error' in p.stderr or (p.returncode==1 and os.path.exists(d+'/data/pl/pl0000.dtt'))
    shutil.rmtree(d); return (i,p.returncode,p.stderr[:1500]) if bad else p.returncode
with ThreadPoolExecutor(4) as e: R=list(e.map(one,range(160)))
B=[x for x in R if isinstance(x,tuple)]; print(f'{R.count(0)} accepted, {R.count(1)} refused cleanly, {len(B)} crashed'); [print(*b) for b in B[:4]]; sys.exit(bool(B))
P
ok "damaged files never crash the converter"
