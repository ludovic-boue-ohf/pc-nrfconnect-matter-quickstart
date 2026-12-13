#!/usr/bin/env python3
"""Merge the images of a sysbuild build into one hex file per core.

Older nRF Connect SDK versions wrote merged.hex (and merged_CPUNET.hex for
the nRF5340 network core) at the top of the build directory. Recent versions
(v3.x) no longer do: each sysbuild domain (MCUboot, application, Matter
factory data, network core image...) has its own hex file, and west flash
programs them one by one.

This script rebuilds the merged files from the build itself:
  - domains.yaml lists the domains to program (flash_order),
  - <domain>/zephyr/runners.yaml gives the hex file of each domain,
  - <domain>/CMakeCache.txt gives the board target, which tells whether the
    domain runs on the network core (".../cpunet").

If merged.hex exists (older SDK), it is copied as is.

Usage:
  merge_sysbuild_hex.py BUILD_DIR OUT_APP_HEX [--cpunet OUT_CPUNET_HEX]

Run it with the toolchain's Python (it needs PyYAML and intelhex).
"""

import argparse
import os
import re
import shutil
import sys

import yaml
from intelhex import IntelHex


def domain_board(domain_dir):
    cache = os.path.join(domain_dir, "CMakeCache.txt")
    with open(cache, encoding="utf-8") as f:
        for line in f:
            match = re.match(r"^BOARD:STRING=(.*)$", line.strip())
            if match:
                return match.group(1)
    raise RuntimeError(f"BOARD not found in {cache}")


def domain_hex(domain_dir):
    zephyr_dir = os.path.join(domain_dir, "zephyr")
    runners = os.path.join(zephyr_dir, "runners.yaml")
    if not os.path.isfile(runners):
        return None
    with open(runners, encoding="utf-8") as f:
        config = (yaml.safe_load(f) or {}).get("config", {})
    hex_file = config.get("hex_file")
    if not hex_file:
        return None
    if not os.path.isabs(hex_file):
        hex_file = os.path.join(zephyr_dir, hex_file)
    return hex_file


def collect_images(build_dir):
    """Return {"app": [hex, ...], "cpunet": [hex, ...]} in flash order."""
    with open(os.path.join(build_dir, "domains.yaml"), encoding="utf-8") as f:
        domains = yaml.safe_load(f)

    dirs = {d["name"]: d["build_dir"] for d in domains["domains"]}
    order = domains.get("flash_order") or list(dirs)

    images = {"app": [], "cpunet": []}
    for name in order:
        domain_dir = dirs[name]
        hex_file = domain_hex(domain_dir)
        if hex_file is None:
            continue
        if not os.path.isfile(hex_file):
            raise RuntimeError(f"{name}: hex file not found: {hex_file}")
        core = "cpunet" if "/cpunet" in domain_board(domain_dir) else "app"
        images[core].append((name, hex_file))
    return images


def merge(images, output):
    merged = IntelHex()
    for name, hex_file in images:
        try:
            merged.merge(IntelHex(hex_file), overlap="error")
        except Exception as err:  # intelhex raises its own error types
            raise RuntimeError(f"cannot merge {name} ({hex_file}): {err}")
    os.makedirs(os.path.dirname(os.path.abspath(output)), exist_ok=True)
    merged.write_hex_file(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build_dir")
    parser.add_argument("out_app")
    parser.add_argument("--cpunet", help="output file for the network core")
    args = parser.parse_args()

    legacy_app = os.path.join(args.build_dir, "merged.hex")
    if os.path.isfile(legacy_app):
        shutil.copyfile(legacy_app, args.out_app)
        print(f"{args.out_app}: copied merged.hex")
        if args.cpunet:
            legacy_net = os.path.join(args.build_dir, "merged_CPUNET.hex")
            if not os.path.isfile(legacy_net):
                raise RuntimeError("merged_CPUNET.hex not found")
            shutil.copyfile(legacy_net, args.cpunet)
            print(f"{args.cpunet}: copied merged_CPUNET.hex")
        return

    images = collect_images(args.build_dir)
    if not images["app"]:
        raise RuntimeError("no application core image found")
    merge(images["app"], args.out_app)
    print(f"{args.out_app}: " + ", ".join(n for n, _ in images["app"]))

    if args.cpunet:
        if not images["cpunet"]:
            raise RuntimeError("no network core image found")
        merge(images["cpunet"], args.cpunet)
        print(f"{args.cpunet}: " + ", ".join(n for n, _ in images["cpunet"]))
    elif images["cpunet"]:
        raise RuntimeError(
            "the build has network core images but no --cpunet output was given"
        )


if __name__ == "__main__":
    try:
        main()
    except RuntimeError as err:
        print(f"Error: {err}", file=sys.stderr)
        sys.exit(1)
