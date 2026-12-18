"""Correlate ReleaseProbe SWEEP records with one explicitly selected final mesh (Python 3.10+)."""

import argparse
import math
import struct
from pathlib import Path


class Surface:
    """Read v79 mesh snapshots and query walkable faces in ship-local metres."""

    def __init__(self, path):
        """Load a snapshot from path. Reject partial writes before interpreting triangle indices."""
        data = path.read_bytes()
        version, nv, nt = struct.unpack_from("<3I", data)
        start = 12 + 16 * nv
        if version != 79 or len(data) != start + 24 * nt:
            raise ValueError(f"Unexpected mesh format or length: {path}")
        vertices = [v[:3] for v in struct.iter_unpack("<4f", data[12:start])]
        faces = list(struct.iter_unpack("<6HfII", data[start:]))
        self.triangles = []
        self.edges = []
        for i, face in enumerate(faces):
            if face[7] & 0x20:
                continue
            points = [vertices[j] for j in face[:3]]
            self.triangles.append((i, points))
            for side, neighbor in enumerate(face[3:6]):
                if neighbor >= nt or faces[neighbor][7] & 0x20:
                    self.edges.append((i, side, points[side], points[(side + 1) % 3]))

    def query(self, point):
        """Return containing face IDs and closest open edge to point within a 25 cm height band."""
        x, y, z = point
        hits = []
        for i, (a, b, c) in self.triangles:
            if not min(a[0], b[0], c[0]) <= x <= max(a[0], b[0], c[0]):
                continue
            area = (b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0])
            if abs(area) < 1e-10:
                continue
            u = ((x-a[0])*(c[1]-a[1]) - (y-a[1])*(c[0]-a[0])) / area
            v = ((b[0]-a[0])*(y-a[1]) - (b[1]-a[1])*(x-a[0])) / area
            if min(u, v, 1-u-v) >= -1e-7 and abs(a[2]*(1-u-v)+u*b[2]+v*c[2]-z) <= 0.25:
                hits.append(i)

        best = (math.inf, -1, -1)
        for i, side, a, b in self.edges:
            dx, dy = b[0]-a[0], b[1]-a[1]
            t = ((x-a[0])*dx+(y-a[1])*dy) / max(dx*dx+dy*dy, 1e-12)
            t = min(1, max(0, t))
            if abs(a[2]+t*(b[2]-a[2])-z) <= 0.25:
                best = min(best, (math.hypot(x-a[0]-t*dx, y-a[1]-t*dy), i, side))
        return hits, best


def main():
    """Read the specified session log and mesh. Optionally restrict output by actor and sequence."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("mesh", type=Path)
    parser.add_argument("--actor")
    parser.add_argument("--seq")
    args = parser.parse_args()
    surface = Surface(args.mesh)
    cache = {}
    for line in args.log.read_text(encoding="utf-8", errors="replace").splitlines():
        if " SWEEP " not in line:
            continue
        fields = dict(token.split("=", 1) for token in line.split() if "=" in token)
        if args.actor and args.actor.upper() != fields.get("actor"):
            continue
        if args.seq and args.seq != fields.get("seq"):
            continue
        print(line)
        for label in ("from", "to"):
            if label not in fields:
                continue
            point = tuple(map(float, fields[label].split(",")))
            if len(point) != 3 or not all(map(math.isfinite, point)):
                continue
            if point not in cache:
                cache[point] = surface.query(point)
            hits, (gap, face, side) = cache[point]
            print(f"  {label} faces={hits} gapXY={gap:.4f} nearest={face}:{side}")


if __name__ == "__main__":
    main()
