"""Build and verify the 2.5.2 data package from the registered source worktrees."""

import argparse
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


VERSION = "2.5.2"
SCHEMA = "catgirl.scene-catalog/1"
CATALOG_REF = "sha256:a910cbc66238b0e4b7bda8e8320a3f7bd7a78934edbba78e98dc6f7d50b44d1c"
GRAPH_SHA256 = "f78e0f5957de25d7d0e1db4fe3afce15b13a9954b5dc0b50c0d81b76e06ca614"
SOURCE_HASHES = {
    "catalog.json": "022280308a8d09d2ef7ef3b898eb756d76665f670e72749291bf23a0e08f2962",
    "outfits.json": "1f69509f9a00d2df3870ea3147382e308f6dabcfbc784516a2f37ab64df19ebd",
    "prefabs.json": "8238e09985222ce8cbaba834f8331e2ca14aec540d173924d0817784062f50f6",
    "scene25.json": "9d9cac2c4885a385b6284b2e41031807cd5bcbdf31c2e447cc1a5255f795294e",
}
EXPLORER_INPUT_HASHES = {
    "data/graph.json": "3bf7bea89f5892e1ddbbf4224a4ea60d5ff635eb34012850ca6ced6b769226e7",
    "data/layout-continuity.json": "30a4e30dd33f1e6acd5118b467a5f372bc69e3cef3703440485edb9452ff2ffe",
    "data/mapa_macros_grafo.json": "a644653e5500eb841216f04764bf983e9c440f74d13704ec8c0c3a1bac158ac8",
}
GENERATOR_FILES = ("tools/build_scene25.py", "tools/normalize.py", "tools/topology.py")
PACKAGE_FILES = ("graph.json", "scene25.json", "explorer/mapa_macros_grafo.json", "manifest.json")
GRAPH_COUNTS = {"vertices": 7387, "edges": 13266, "dimensions": 93}


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_pinned(path, expected):
    raw = path.read_bytes()
    if sha256(raw) != expected:
        raise ValueError(f"Unexpected SHA-256 for {path}")
    return raw


def write_snapshot(root, relative_path, raw):
    path = root / relative_path
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(raw)


def snapshot_inputs(studio, explorer, snapshot):
    for checkout in (studio, explorer):
        if not (checkout / ".git").is_file():
            raise ValueError(f"Expected the registered linked worktree at {checkout}")

    for name, expected in SOURCE_HASHES.items():
        relative_path = f"data/{name}" if name == "scene25.json" else f"data/source/{name}"
        studio_source = read_pinned(studio / "data" / name, expected)
        explorer_source = read_pinned(explorer / relative_path, expected)
        if studio_source != explorer_source:
            raise ValueError(f"The source worktrees disagree on {name}")
        write_snapshot(snapshot, relative_path, explorer_source)
    for relative_path, expected in EXPLORER_INPUT_HASHES.items():
        write_snapshot(snapshot, relative_path, read_pinned(explorer / relative_path, expected))
    for relative_path in GENERATOR_FILES:
        write_snapshot(snapshot, relative_path, (explorer / relative_path).read_bytes())

    prefabs = json.loads((snapshot / "data/source/prefabs.json").read_bytes())["prefabs"]
    if len(prefabs) != 105:
        raise ValueError(f"Expected 105 prefabs, found {len(prefabs)}")


def verify_generated(generated, snapshot):
    manifest = json.loads((generated / "manifest.json").read_bytes())
    canonical_hashes = "".join(f"{name}={value}\n" for name, value in sorted(SOURCE_HASHES.items()))
    expected_ref = "sha256:" + sha256(canonical_hashes.encode("utf-8"))
    if expected_ref != CATALOG_REF or manifest["catalogRef"] != expected_ref:
        raise ValueError("Generated catalog reference does not match the pinned source files")
    if manifest["schemaVersion"] != SCHEMA or manifest["files"] != SOURCE_HASHES:
        raise ValueError("Unexpected scene catalog schema or source file hashes")

    graph = json.loads(read_pinned(generated / "graph.json", GRAPH_SHA256))
    if manifest["graphSha256"] != GRAPH_SHA256 or manifest["statistics"] != graph["statistics"]:
        raise ValueError("The scene manifest disagrees with graph.json")
    for key, count in GRAPH_COUNTS.items():
        if len(graph[key]) != count or graph["statistics"][key] != count:
            raise ValueError(f"Expected {count} graph {key}")
    prefab_axis = next(axis for axis in graph["dimensions"] if axis["name"] == "prefabs.selection")
    if len(prefab_axis["choices"]) != 105:
        raise ValueError("The prefab dimension does not preserve all 105 prefabs")
    if (generated / "scene25.json").read_bytes() != (snapshot / "data/scene25.json").read_bytes():
        raise ValueError("Generated scene25.json differs from the validated source")

    map_name = "mapa_macros_grafo.json"
    source_map = json.loads((snapshot / "data" / map_name).read_bytes())
    source_map["generated_revision"].update(dataset_sha256=GRAPH_SHA256, edges=GRAPH_COUNTS["edges"])
    if json.loads((generated / map_name).read_bytes()) != source_map:
        raise ValueError("The generated Explorer map changed beyond its graph identity")


def publish(staged, destination):
    try:
        staged.rename(destination)
    except OSError:
        if not destination.is_dir():
            raise
        for file in PACKAGE_FILES:
            if (destination / file).read_bytes() != (staged / file).read_bytes():
                raise ValueError(f"Existing catalog package differs at {destination / file}")


def main():
    engine = Path(__file__).resolve().parents[1]
    workspace = engine.parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--studio-source", type=Path, default=workspace / "CatgirlStudio")
    parser.add_argument("--calibrator-source", type=Path, default=workspace / "CatgirlsCalibrator")
    args = parser.parse_args()
    build = engine / "build" / "sdk"
    destination = workspace / "SDKs" / "CatgirlEngine" / "catalogs" / VERSION
    build.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="catalog-", dir=build) as temporary:
        scratch = Path(temporary)
        snapshot = scratch / "input"
        generated = scratch / "generated"
        staged = scratch / "package"
        snapshot_inputs(args.studio_source, args.calibrator_source, snapshot)
        subprocess.run(
            [sys.executable, "-B", str(snapshot / GENERATOR_FILES[0]), str(snapshot), str(generated)],
            check=True,
        )
        verify_generated(generated, snapshot)
        (staged / "explorer").mkdir(parents=True)
        for file in PACKAGE_FILES:
            shutil.copyfile(generated / Path(file).name, staged / file)
        destination.parent.mkdir(parents=True, exist_ok=True)
        publish(staged, destination)

    print(f"Verified catalog {VERSION}: {CATALOG_REF}")
    print(f"Graph SHA-256: {GRAPH_SHA256}")
    print(f"Data package: {destination}")


if __name__ == "__main__":
    main()
