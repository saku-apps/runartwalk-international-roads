# Pedestrian networks
© [OpenStreetMap contributors](https://www.openstreetmap.org/copyright). Derived databases available under [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
Public OSM extracts from [Geofabrik](https://download.geofabrik.de/). Exact sources and geographic windows are in build.sh. Run with bash, Python 3 and osmium-tool on Linux. No app or user information is needed.
Each .roads file contains a little-endian uint32 JSON header length, JSON tile index, node records and SHA-256 trailer. Coordinates use microdegrees within 0.01 degree tiles. Edges refer to node indexes, high bit indicates stairs.
Coverage depends on mapping and access tags. These are pedestrian routing inputs, not a guarantee of access or safety. Check local signs. Releases are generated on changes to the builder or manual dispatch.
