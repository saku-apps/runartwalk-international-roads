set -euo pipefail
mkdir -p out
source_map() {
  url="https://download.geofabrik.de/$1-latest.osm.pbf"
  curl --retry 2 -fsSL "$url" -o source.osm.pbf
  stamp=$(osmium fileinfo -g header.option.osmosis_replication_timestamp source.osm.pbf)
  if [[ -z "$stamp" ]]; then stamp=$(osmium fileinfo -e -g data.timestamp.last source.osm.pbf); fi
  [[ "$stamp" =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2} ]]
}
pack() {
  osmium extract --overwrite --set-bounds -b "$3,$2,$5,$4" -s complete_ways source.osm.pbf -o extract.osm.pbf
  osmium tags-filter --overwrite extract.osm.pbf w/highway r/type=restriction,restriction:foot -o ways.osm.pbf
  osmium extract --overwrite --set-bounds -b "$3,$2,$5,$4" -s complete_ways ways.osm.pbf -o roads.osm.pbf
  python3 build.py roads.osm.pbf "out/$1.roads" "$1" "${stamp:0:10}" "$2" "$3" "$4" "$5"
}
source_map asia/malaysia-singapore-brunei
pack singapore 1.14 103.59 1.49 104.42
source_map europe/france/bretagne
pack rennes 47.90 -1.95 48.34 -1.39
pack dinan 48.23 -2.42 48.72 -1.78
pack quimper 47.82 -4.42 48.18 -3.82
source_map europe/france/ile-de-france
pack versailles 48.67 1.90 48.96 2.24
