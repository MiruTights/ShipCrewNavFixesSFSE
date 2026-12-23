"""Correlate alpha.3 route events offline, without assuming a missing event means rejection."""

import argparse
from collections import Counter
from pathlib import Path


def analyze(lines, actor=None):
    """Return observed builds and outcomes for one log stream and optional hex form ID."""
    builds, offers, results, excursions = {}, {}, {}, set()
    for line in lines:
        parts = line.split()
        if len(parts) < 4 or parts[2] not in {
            "ROUTE_BUILT", "ROUTE_OFFER", "ROUTE_RESULT", "ROUTE_SHAPE"
        }:
            continue
        row = dict(token.split("=", 1) for token in parts if "=" in token)
        if "id" not in row:
            continue
        event = int(row["id"])
        if parts[2] == "ROUTE_SHAPE":
            if row.get("excursion") == "1" and row.get("stage") == "built":
                excursions.add(event)
        elif parts[2] == "ROUTE_RESULT":
            results[event] = row.get("outcome", "unknown")
        elif parts[2] == "ROUTE_OFFER":
            offers[event] = row
        elif row.get("ok") == "1" and row.get("known") == "1":
            builds[event] = row

    pending, matches = {}, {}
    for event in sorted(builds.keys() | offers.keys()):
        row = builds.get(event) or offers[event]
        key = tuple(row.get(k) for k in ("actor", "seq", "req", "solution", "count", "flag"))
        if event in builds:
            pending[key] = event
        elif key in pending:
            matches[pending.pop(key)] = event

    for event, row in sorted(builds.items()):
        if actor and row["actor"] != actor:
            continue
        offer = matches.get(event)
        yield dict(actor=row["actor"], seq=row["seq"], built=event, offer=offer,
                   outcome=results.get(offer, "no_result" if offer else "unmatched"),
                   site=offers.get(offer, {}).get("site", "-"), excursion=event in excursions)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--actor", type=lambda value: f"{int(value, 16):08X}")
    args = parser.parse_args()
    with args.log.open(encoding="utf-8-sig", errors="replace") as stream:
        rows = list(analyze(stream, args.actor))
    for item in rows:
        print(" ".join(f"{key}={value}" for key, value in item.items()))
    print(Counter(item["outcome"] for item in rows))
