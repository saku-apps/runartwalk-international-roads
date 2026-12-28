#!/usr/bin/env python3
"""Build a compact on-device pedestrian graph from a bounded OSM extract."""

import argparse
import base64
from collections import defaultdict
import datetime
import gzip
import hashlib
import math
import subprocess
import json
from pathlib import Path
import struct
import tempfile
import xml.etree.ElementTree as ET
import xml.parsers.expat

WALKABLE = {
    "footway", "pedestrian", "steps", "living_street", "residential",
    "unclassified", "tertiary", "path",
}
GRANTED = {"yes", "designated", "permissive", "official"}
EXCLUDED = {
    "motorway", "motorway_link", "trunk", "trunk_link", "construction",
    "proposed", "busway", "raceway", "corridor",
}


def permitted_way(tags):
    kind = tags.get("highway")
    if not kind or kind in EXCLUDED or tags.get("area") == "yes":
        return False
    if any(key.endswith(":conditional") for key in tags):
        return False
    if any(key in tags for key in ("opening_hours", "construction", "disused", "abandoned")):
        return False
    if tags.get("route") == "ferry" or tags.get("indoor") == "yes":
        return False
    if tags.get("foot", "yes") not in GRANTED or tags.get("access", "yes") not in GRANTED:
        return False
    sidewalk = tags.get("sidewalk") in {"yes", "both", "left", "right"}
    if tags.get("sac_scale", "hiking") != "hiking":
        return False
    if kind in {"footway", "path", "steps", "pedestrian"} and tags.get("oneway") in {"yes", "-1", "1", "true"}:
        if "oneway:foot" not in tags:
            return False
    return (tags.get("foot") in GRANTED or kind in WALKABLE or sidewalk
            or (kind == "service" and tags.get("service", "alley") == "alley"))


def city_extract(path, bounds, *, cells=None):
    """Read a sorted city XML extract without building a city-sized XML tree."""
    south, west, north, east = bounds
    nodes, ways, restricted = {}, [], set()
    active = position = None
    phase = 0
    tags, refs = {}, []
    covered = False

    def start(name, attrs):
        nonlocal active, position, phase, covered
        if name == "bounds":
            covered = (float(attrs["minlat"]) <= south and float(attrs["minlon"]) <= west
                       and float(attrs["maxlat"]) >= north and float(attrs["maxlon"]) >= east)
        elif name in ("node", "way", "relation"):
            if name == "node":
                if phase:
                    raise ValueError("Expected nodes before ways")
                lat = float(attrs["lat"])
                if not south <= lat <= north:
                    return
                lon = float(attrs["lon"])
                if not west <= lon <= east:
                    return
                position = (round(lat * 1e6), round(lon * 1e6))
                if cells is not None and (position[0] // 10000, position[1] // 10000) not in cells:
                    return
            else:
                phase = 1
            active = int(attrs["id"])
            tags.clear()
            refs.clear()
        elif active is not None:
            if name == "tag":
                tags[attrs["k"]] = attrs["v"]
            elif name == "nd" or (name == "member" and attrs["type"] == "way"):
                refs.append(int(attrs["ref"]))

    def end(name):
        nonlocal active
        if active is None or name not in ("node", "way", "relation"):
            return
        if name == "node":
            if (tags.get("barrier") in (None, "bollard") and tags.get("locked") != "yes"
                    and tags.get("highway") != "construction" and "opening_hours" not in tags
                    and not any(k.endswith(":conditional") for k in tags)
                    and tags.get("foot", "yes") in GRANTED and tags.get("access", "yes") in GRANTED):
                nodes[active] = position
        elif name == "way" and permitted_way(tags):
            direction = tags.get("oneway:foot", "no")
            if direction in ("yes", "no", "-1") and any(n in nodes for n in refs):
                ways.append((active, tuple(refs), tags["highway"] == "steps",
                             direction != "-1" and tags.get("foot:forward", "yes") in GRANTED,
                             direction != "yes" and tags.get("foot:backward", "yes") in GRANTED))
        elif name == "relation" and (tags.get("type") == "restriction:foot"
                                     or any(k == "restriction:foot" or k.startswith("restriction:foot:") for k in tags)):
            restricted.update(refs)
        active = None

    def reject_doctype(*_):
        raise ValueError("Unexpected document type")

    parser = xml.parsers.expat.ParserCreate()
    parser.StartDoctypeDeclHandler = reject_doctype
    parser.StartElementHandler = start
    parser.EndElementHandler = end
    if path.suffix == ".pbf":
        # osmium-tool is a build-host dependency only. Never publish an incomplete stream.
        with subprocess.Popen(["osmium", "cat", "-f", "osm", str(path.resolve())], stdout=subprocess.PIPE) as proc:
            with proc.stdout as stream:
                parser.ParseFile(stream)
            if proc.wait():
                raise ValueError("PBF conversion failed")
    else:
        with (gzip.open if path.suffix == ".gz" else open)(path, "rb") as f:
            parser.ParseFile(f)
    if not covered:
        raise ValueError("Extract does not cover the requested bounds")
    links = defaultdict(dict)
    for way, refs, stairs, forward, backward in ways:
        if way in restricted:
            continue
        # Do not bridge across an excluded node, even if the next node is passable.
        for a, b in zip(refs, refs[1:]):
            if a not in nodes or b not in nodes or nodes[a] == nodes[b]:
                continue
            if forward:
                links[a][b] = stairs or links[a].get(b, False)
            if backward:
                links[b][a] = stairs or links[b].get(a, False)
    return nodes, links


def city_pack(args):
    stamp = datetime.date.fromisoformat(args.snapshot).isoformat()
    nodes, links = city_extract(args.input, args.bounds)
    connected = set(links)
    for targets in links.values():
        connected.update(targets)
    if not links or len(connected) >= 2**31:
        raise ValueError("Invalid graph size")
    tiles = defaultdict(list)
    for node in sorted(connected):
        lat, lon = nodes[node]
        tiles[lat // 10000, lon // 10000].append(node)
    order = sorted(tiles)
    ids = {n: i for i, n in enumerate(n for key in order for n in tiles[key])}
    payload, index = bytearray(), []
    for row, col in order:
        tile = tiles[row, col]
        index.append([row, col, ids[tile[0]], len(tile), len(payload)])
        for node in tile:
            lat, lon = nodes[node]
            outgoing = links.get(node, {})
            payload.extend(struct.pack("<HHB", lat % 10000, lon % 10000, len(outgoing)))
            for target, stairs in sorted(outgoing.items()):
                payload.extend(struct.pack("<I", ids[target] | (int(stairs) << 31)))
    header = json.dumps(dict(
        version=2, city=args.city, snapshot=stamp, tiles=index,
        bounds=dict(zip(("south", "west", "north", "east"), args.bounds)),
        source="© OpenStreetMap contributors via Geofabrik, ODbL 1.0",
        license="https://opendatacommons.org/licenses/odbl/1-0/"),
        separators=(",", ":")).encode()
    data = struct.pack("<I", len(header)) + header + payload
    args.output.write_bytes(data + hashlib.sha256(data).digest())
    if len(connected) < 5000 or len(data) > 32000000:
        raise ValueError("Unexpected size")
    print(args.city, len(connected), len(data))

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("city")
    parser.add_argument("snapshot")
    parser.add_argument("bounds", type=float, nargs=4)
    city_pack(parser.parse_args())
