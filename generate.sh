#!/bin/bash
set -euo pipefail
ulimit -n 4096
mkdir out
g++ -O3 -std=c++17 extract.cpp -lz -o extract
process(){
  local name=$1 src=$2
  echo "Processing $name: $src"
  mkdir "$name"
  curl --fail --location --proto '=https' --proto-redir '=https' --connect-timeout 25 --max-time 11700 --speed-limit 15000 --speed-time 120 --retry 3 --retry-all-errors --retry-delay 45 -sS -R -o map.pbf "$src-latest.osm.pbf"
  ./extract "../map.pbf" "$name" "$name" "$(date -u -r map.pbf +%F)"
  rm map.pbf
  if [[ "$name" != francetaaf && "$name" != clipperton ]];then compgen -G "out/${name}_*.roads" >/dev/null; fi
}
geo=https://download.geofabrik.de
osm=https://download.openstreetmap.fr/extracts
case "$REGION" in
 fr) process fr "$geo/europe/france";;
 tw) process tw "$geo/asia/taiwan";;
 kr) process kr "$geo/asia/south-korea";;
 dom)
  for name in guadeloupe guyane martinique mayotte reunion;do process "$name" "$geo/europe/france/$name";done
  for name in new_caledonia polynesie wallis_et_futuna france_taaf clipperton;do process "${name//_/}" "$osm/oceania/$name";done
  for name in saint_barthelemy saint_martin;do process "${name//_/}" "$osm/central-america/$name";done
  process spm "$osm/north-america/saint_pierre_et_miquelon";;
 *) exit 2;;
esac
python3 -B - <<'PY'
import json,struct,hashlib,datetime,pathlib,os
files=sorted(pathlib.Path('out').glob('*.roads'))
assert {'fr':320,'kr':30,'tw':10,'dom':15}[os.environ['REGION']]<=len(files)<=990,len(files)
for file in files:
    data=file.read_bytes()
    h=json.loads(data[4:4+struct.unpack('<I',data[:4])[0]])
    assert h['city']==file.stem and h['tiles'] and len(data)<24000000
    assert 0<=(datetime.date.today()-datetime.date.fromisoformat(h['snapshot'])).days<=60
    with file.open('ab') as output: output.write(hashlib.sha256(data).digest())
    file.rename(file.with_name(file.stem+'-'+h['snapshot']+'.roads'))
print(len(files),'validated assets')
PY
