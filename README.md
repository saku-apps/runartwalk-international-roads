# Pedestrian networks

© [OpenStreetMap contributors](https://www.openstreetmap.org/copyright). These derived databases are available under [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/). [Public downloads](https://github.com/saku-apps/runartwalk-international-roads/releases) include all generated road tiles. Source extracts come from [Geofabrik](https://download.geofabrik.de/) and [OpenStreetMap France](https://download.openstreetmap.fr/extracts/).

## Regional data

See generate.sh for exact inputs, extract.cpp for pedestrian access filtering and tile encoding, and .github/workflows/regional.yml for the monthly UTC schedule (03:23 on days 3, 9, 16 and 23 for fr, tw, kr and dom respectively). These cover metropolitan France including Corsica, Taiwan, South Korea and French overseas extracts where roads exist. Coverage depends on map completeness and access tags. Check local signs and actual conditions.

Run REGION=tw bash generate.sh in a clean Linux working directory with g++, zlib headers, Python 3 and curl. Each .roads file contains a little-endian uint32 JSON header length, JSON tile index, node records and SHA-256 trailer. Coordinates use microdegrees within 0.01 degree tiles. Edges refer to node indexes, high bit indicates stairs. Overlapping half-degree cells subdivide in dense areas.

feed/<region>.json contains a base64 body and Ed25519 signature over the decoded body. Pin the verification key independently. Verify region, freshness, sequence and release tag, then verify file size and SHA-256 against the signed assets entry before decoding. Asset names are the entry key, a hyphen, the entry date and .roads. A new release alone does not activate an update. Only the main-branch signing environment uses the regional signing secret. No client data or Japanese infrastructure credentials are needed.

The original build.sh and build.py produce the separate static release for older clients.
