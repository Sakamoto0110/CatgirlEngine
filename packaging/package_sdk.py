"""Build the reproducible Windows x64 CatgirlEngine SDK candidate."""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from package_catalog import CATALOG_REF, GRAPH_COUNTS, GRAPH_SHA256, SOURCE_HASHES, VERSION as CATALOG_VERSION
from package_catalog import read_pinned, sha256


PRODUCT = "CatgirlEngine"
VERSION = "0.2.0.0"
BUILD_SCOPE = "rename0200"
# the last release under the former product name; 0.2.0.0 keeps its ABI and exports
BASELINE_PRODUCT = "CatgirlGraphEngine"
BASELINE_VERSION = "0.1.0.5"
BASELINE_SCOPE = "capacity1024"
BASELINE_SDK_ID = "sha256:7bc2fe6ac5d57a93fd3da6b0cc51816bf03e3c097baa7013cebd18ca39acde30"
ABI_VERSION = 1
RUNTIME = f"bin/{PRODUCT}.dll"
IMPORT_LIB = f"lib/{PRODUCT}.lib"
PUBLIC_HEADER = f"include/{PRODUCT}/{PRODUCT}.h"
CMAKE_DIR = f"lib/cmake/{PRODUCT}"
LICENSE_DIR = f"share/licenses/{PRODUCT}"
EDIT_FIXTURE = "fixtures/calibrated-connection-weight-edit.json"
CATALOG_FILES = ("graph.json", "scene25.json", "manifest.json")
SYSTEM_DLLS = {"advapi32.dll", "bcrypt.dll", "kernel32.dll", "ntdll.dll"}
LICENSE_FILES = ("LICENSE", "LICENSE.txt", "LICENSE.md", "COPYING", "COPYING.txt", "NOTICE", "NOTICE.txt")


def run(*command, **kwargs):
    try:
        return subprocess.run([str(part) for part in command], check=True, **kwargs)
    except subprocess.CalledProcessError as error:
        for output in (error.stdout, error.stderr):
            if output:
                print(output, file=sys.stderr, end="")
        raise


def tool_path(name, installed_pattern):
    path = shutil.which(name)
    if path:
        return path
    vswhere = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    result = run(
        vswhere, "-latest", "-products", "*", "-find", installed_pattern,
        capture_output=True, text=True,
    ).stdout.splitlines()
    if not result:
        raise FileNotFoundError(f"Unable to find {name}; specify the executable explicitly")
    return result[0]


def install_sdk(args, engine, build, stage):
    run(
        args.cmake, "-S", engine, "-B", build, "-G", args.generator, "-A", "x64",
        "-DBUILD_TESTING=OFF",
        "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded", "-DCMAKE_SHARED_LINKER_FLAGS=/Brepro",
    )
    run(args.cmake, "--build", build, "--config", "Release", "--target", PRODUCT, "--parallel", "4")
    stage_sdk(args, engine, build, stage)


def stage_sdk(args, engine, build, stage):
    run(args.cmake, "--install", build, "--config", "Release", "--prefix", stage)

    for file in (
        RUNTIME, IMPORT_LIB, PUBLIC_HEADER,
        f"{CMAKE_DIR}/{PRODUCT}Config.cmake", f"{CMAKE_DIR}/{PRODUCT}ConfigVersion.cmake",
        f"{CMAKE_DIR}/{PRODUCT}Targets.cmake", f"{CMAKE_DIR}/{PRODUCT}Targets-release.cmake",
        f"{LICENSE_DIR}/nlohmann-json.LICENSE.MIT",
        f"share/doc/{PRODUCT}/weighted-selection.md",
        f"share/doc/{PRODUCT}/calibrated-connections.md",
        f"share/doc/{PRODUCT}/{EDIT_FIXTURE}",
    ):
        if not (stage / file).is_file() or (stage / file).stat().st_size == 0:
            raise ValueError(f"Missing SDK file: {file}")
    shutil.copyfile(engine / "packaging/NOTICE.txt", stage / LICENSE_DIR / "NOTICE.txt")
    for file in LICENSE_FILES:
        if (engine / file).is_file():
            shutil.copyfile(engine / file, stage / LICENSE_DIR / f"engine-{file}")


def validate_imports(dumpbin, runtime):
    headers = run(dumpbin, "/nologo", "/headers", runtime, capture_output=True, text=True).stdout
    if not re.search(r"(?im)^\s*8664 machine\b", headers):
        raise ValueError("The Engine DLL is not an x64 PE binary")
    contents = run(dumpbin, "/nologo", "/dependents", runtime, capture_output=True, text=True).stdout
    imports = set(re.findall(r"(?im)^[ \t]+([\w.-]+\.dll)[ \t]*$", contents.lower()))
    if not imports or imports - SYSTEM_DLLS:
        raise ValueError(f"Unexpected DLL dependency list: {sorted(imports)}")
    return sorted(imports)


def read_exports(dumpbin, runtime):
    contents = run(dumpbin, "/nologo", "/exports", runtime, capture_output=True, text=True).stdout
    names = re.findall(r"(?m)^[ \t]+\d+[ \t]+[0-9A-Fa-f]+[ \t]+[0-9A-Fa-f]+[ \t]+(\S+)", contents)
    if not names or len(names) != len(set(names)):
        raise ValueError(f"Unexpected export table in {runtime}")
    return set(names)


def validate_header(sdk, version, product=PRODUCT):
    public_header = f"include/{product}/{product}.h"
    header = (sdk / public_header).read_text(encoding="utf-8")
    constants = {
        name: int(value)
        for name, value in re.findall(r"(?m)^#define[ \t]+(CGE_\w+)[ \t]+UINT32_C\((\d+)\)", header)
    }
    reported_version = ".".join(str(constants[f"CGE_VERSION_{part}"]) for part in ("MAJOR", "MINOR", "PATCH", "BUILD"))
    if reported_version != version or constants["CGE_ABI_VERSION"] != ABI_VERSION:
        raise ValueError(f"Header at {sdk / public_header} declares {reported_version} "
                         f"ABI {constants['CGE_ABI_VERSION']}; expected {version} ABI {ABI_VERSION}")
    return constants


def validate_abi(dumpbin, candidate, baseline):
    previous = validate_header(baseline, BASELINE_VERSION, BASELINE_PRODUCT)
    current = validate_header(candidate, VERSION)
    broken = sorted(name for name, value in previous.items()
                    if not name.startswith("CGE_VERSION_") and current.get(name) != value)
    if broken:
        raise ValueError(f"Existing ABI constants changed: {broken}")
    additions = {name: value for name, value in current.items() if name not in previous}
    if additions:
        raise ValueError(f"Unexpected ABI constants: {additions}")
    old_exports = read_exports(dumpbin, baseline / f"bin/{BASELINE_PRODUCT}.dll")
    exports = read_exports(dumpbin, candidate / RUNTIME)
    header = (candidate / PUBLIC_HEADER).read_text(encoding="utf-8")
    declared = set(re.findall(r"(?m)^CGE_API\s+[^;#]+?\bCGE_CALL\s+(cge_v1_\w+)\s*\(", header))
    if old_exports != exports or exports != declared:
        raise ValueError(f"Export mismatch; baseline differs by {sorted(old_exports ^ exports)}, "
                         f"header missing {sorted(exports - declared)}, DLL missing {sorted(declared - exports)}")
    return sorted(exports)


def write_weighted_probes(probe):
    axis = "catalog#/k:vars/k:format"
    prefab = "prefabs#/k:prefabs/id:mirror-selfie-full"
    values = {"portrait": 0.75, "landscape": -0.25}
    revision = "sdk-smoke-1"
    write_json(probe / "weighted-scene.json", {
        "schemaVersion": "catgirl.scene-draft/1", "catalogRef": CATALOG_REF,
        "scene": {"attributes": {"camera": "full", "background": "exp2-dressing-mirror", "format": "portrait"}},
        "characters": {"smoke": {"attributes": {}, "pose": {"prefabId": "mirror-selfie-full"}}},
        "activeCharacterIds": ["smoke"], "interactions": [],
    })
    request = {
        "alternatives": [{"id": fmt, "assignments": [{"owner": "$scene", "axis": axis,
                          "value": f"{axis}/k:options/id:{fmt}"}]} for fmt in values],
        "preferenceRevision": revision,
        "preferences": {
            "schemaVersion": "catgirl.scene-preferences/1", "catalogRef": CATALOG_REF, "revision": revision,
            "edges": [{"from": prefab, "to": f"{axis}/k:options/id:{fmt}", "scope": "actor-scene", "weight": weight}
                      for fmt, weight in values.items()],
        },
    }
    write_json(probe / "weighted-rank.json", request)
    write_json(probe / "weighted-sample.json", dict(request, temperature="low", seeds=[1, 123, 1]))
    write_json(probe / "connections.json", {
        "operation": "browse", "source": prefab, "owner": "smoke",
        "axis": axis, "query": "landscape", "limit": 1,
    })


def write_connection_edit_probes(probe, stage):
    fixture = json.loads((stage / f"share/doc/{PRODUCT}/{EDIT_FIXTURE}").read_bytes())
    steps = {step["id"]: step for step in fixture["steps"]}
    create = steps["create"]["request"]
    document = {"schemaVersion": "catgirl.scene-preferences/1", "catalogRef": CATALOG_REF,
                "revision": create["nextRevision"],
                "edges": [{key: create["link"][key] for key in ("from", "to", "scope", "weight")}]}
    write_json(probe / "connection-edit-scene.json", fixture["draft"])
    write_json(probe / "connection-edit-preview.json", dict(steps["previewUpdate"]["request"], preferences=document))
    write_json(probe / "connection-edit-update.json", dict(steps["update"]["request"], preferences=document))
    return steps["update"]["expected"]


def validate_consumer(args, engine, stage, catalog, consumer):
    catalog_copy = consumer / "data"
    catalog_copy.mkdir(parents=True)
    for file in CATALOG_FILES:
        shutil.copyfile(catalog / file, catalog_copy / file)
    read_pinned(catalog_copy / "graph.json", GRAPH_SHA256)
    read_pinned(catalog_copy / "scene25.json", SOURCE_HASHES["scene25.json"])
    catalog_manifest = json.loads((catalog_copy / "manifest.json").read_bytes())
    if (catalog_manifest["catalogRef"] != CATALOG_REF or catalog_manifest["graphSha256"] != GRAPH_SHA256
            or catalog_manifest["files"] != SOURCE_HASHES):
        raise ValueError("The catalog package does not match the 2.5.2 identity")

    probe = consumer / "probes"
    probe.mkdir()
    write_json(probe / "scene.json", {
        "schemaVersion": "catgirl.scene-draft/1",
        "catalogRef": CATALOG_REF,
        "scene": {"attributes": {}},
        "characters": {"smoke": {"attributes": {}, "pose": {"prefabId": "idle"}}},
        "activeCharacterIds": ["smoke"],
        "interactions": [],
    })
    write_json(probe / "outfit.json", {
        "outfitsJson": json.dumps({
            "props": {},
            "modes": [{"id": "ready", "main": "full", "slots": []}],
            "defaults": {"mode": "ready"},
            "slots": {},
        }),
        "lists": {},
    })
    write_weighted_probes(probe)
    expected_update = write_connection_edit_probes(probe, stage)

    source = consumer / "src"
    install_copy = consumer / "relocated-sdk"
    build = consumer / "build"
    shutil.copytree(engine / "packaging/smoke", source)
    shutil.copytree(stage, install_copy)
    run(
        args.cmake, "-S", source, "-B", build, "-G", args.generator, "-A", "x64",
        "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded", f"-DSDK_ROOT={install_copy.as_posix()}",
        f"-DSDK_VERSION={VERSION}",
    )
    run(args.cmake, "--build", build, "--config", "Release", "--parallel", "4")

    executable = build / "Release/cge-sdk-smoke.exe"
    dll = executable.with_name(Path(RUNTIME).name)
    read_pinned(dll, sha256((stage / RUNTIME).read_bytes()))
    system = Path(os.environ["SystemRoot"])
    runtime_env = dict(os.environ)
    runtime_env["PATH"] = os.pathsep.join([str(system / "System32"), str(system)])
    result = run(executable, catalog_copy, probe, cwd=consumer, env=runtime_env, capture_output=True, encoding="utf-8",
                 creationflags=subprocess.CREATE_NO_WINDOW)
    metadata, projection, selection, edit, outfit, overlay, npc, rank, sample, connections, preview, update = map(
        json.loads, result.stdout.splitlines())
    if metadata["catalogRef"] != CATALOG_REF:
        raise ValueError("The packaged DLL returned an unexpected catalog reference")
    for key, count in GRAPH_COUNTS.items():
        if metadata["statistics"][key] != count:
            raise ValueError(f"The packaged DLL returned the wrong count for {key}")
    draws = sample.get("sampling", {}).get("draws", [])
    probabilities = {row["id"]: row["probability"] for row in sample.get("candidates", [])}
    breakdowns = update.get("preview", {})
    edit_passed = (preview.get("status") == "ok" and "serialized" not in preview and
                   preview.get("preview") == breakdowns and update.get("status") == "ok" and
                   update.get("revision") == expected_update["revision"] and
                   breakdowns.get("before", {}).get("score") == expected_update["beforeScore"] and
                   breakdowns.get("after", {}).get("score") == expected_update["afterScore"] and
                   json.loads(update["serialized"]) == update["preferences"] and
                   [edge["weight"] for edge in update["preferences"]["edges"]] == [expected_update["savedWeight"]])
    dispatch = {
        5: projection.get("schemaVersion") == "catgirl.studio-projection/1" and projection.get("render") is True,
        6: selection.get("selection", {}).get("prefabId") == "idle",
        7: edit.get("draft", {}).get("catalogRef") == CATALOG_REF,
        8: isinstance(outfit.get("model"), str) and {"key": "outfit.mode", "value": "ready"} in outfit.get("defaults", []),
        9: overlay == {"contradicted": [0, 1]},
        10: npc == {"selection": None},
        11: rank.get("status") == "SAT" and rank.get("ranking") == ["portrait", "landscape"]
            and rank.get("preferenceRevision") == "sdk-smoke-1"
            and [row["breakdown"]["score"] for row in rank["candidates"]] == [-0.25, 0.75],
        12: sample.get("status") == "SAT" and probabilities.keys() == {"portrait", "landscape"}
            and abs(probabilities["portrait"] - 0.98) < 1e-12
            and [row["seed"] for row in draws] == [1, 123, 1] and draws[0] == draws[2]
            and all(row["id"] in probabilities for row in draws),
        13: connections.get("status") == "ok" and connections.get("total") == 1
            and connections["rows"][0]["canAuthor"] and connections["rows"][0]["origin"] == "available"
            and edit_passed,
    }
    failed = [operation for operation, passed in dispatch.items() if not passed]
    if failed:
        raise ValueError(f"Unexpected response from scene operations: {failed}")
    write_json(consumer / "dispatch.json", {
        "5": projection, "6": selection, "7": edit, "8": outfit, "9": overlay, "10": npc,
        "11": rank, "12": sample, "13": connections,
        "13-edit": {"preview": preview, "update": update},
    })
    print(f"Isolated consumer passed with ABI {ABI_VERSION}, version {VERSION}, "
          f"graph counts {GRAPH_COUNTS}, and scene operations 5 through 13.")
    return {"catalogRef": metadata["catalogRef"], "statistics": metadata["statistics"],
            "sceneOperations": list(dispatch), "connectionOperations": ["browse", "preview-update", "update"],
            "dispatchReport": "consumer/dispatch.json"}


def file_hashes(root):
    files = sorted(file for file in root.rglob("*") if file.is_file())
    return {file.relative_to(root).as_posix(): sha256(file.read_bytes()) for file in files}


def source_files(engine):
    files = [engine / name for name in ("CMakeLists.txt", "packaging/NOTICE.txt",
             "docs/weighted-selection.md", "docs/calibrated-connections.md", f"tests/{EDIT_FIXTURE}")]
    files.extend(engine / file for file in LICENSE_FILES if (engine / file).is_file())
    for directory in ("src", "include", "third_party", "packaging/smoke"):
        files.extend(path for path in (engine / directory).rglob("*") if path.is_file())
    return sorted(files)


def snapshot_sources(engine, scratch):
    snapshot = scratch / "sources"
    files = {}
    for path in source_files(engine):
        relative = path.relative_to(engine)
        output = snapshot / relative
        output.parent.mkdir(parents=True, exist_ok=True)
        raw = path.read_bytes()
        output.write_bytes(raw)
        files[relative.as_posix()] = sha256(raw)
    live = {path.relative_to(engine).as_posix(): sha256(path.read_bytes()) for path in source_files(engine)}
    if files != live:
        raise ValueError("Engine sources changed while copying; retry the candidate build")
    spelling = json.dumps(files, sort_keys=True, separators=(",", ":")).encode("utf-8")
    source_id = "sha256:" + sha256(spelling)
    write_json(scratch / "sources.json", {"sourceId": source_id, "files": files})
    return snapshot, source_id, files


def manifest_id(manifest):
    fields = {key: value for key, value in manifest.items() if key != "sdkId"}
    return "sha256:" + sha256(json.dumps(fields, sort_keys=True, separators=(",", ":")).encode("utf-8"))


def write_manifest(stage, runtime_imports, exports):
    manifest = {
        "schemaVersion": "catgirl.graph-engine-sdk/1",
        "product": PRODUCT,
        "version": VERSION,
        "abiVersion": ABI_VERSION,
        "platform": "win-x64",
        "configuration": "Release",
        "runtime": RUNTIME,
        "importLibrary": IMPORT_LIB,
        "includeDirectory": "include",
        "cmakeDirectory": CMAKE_DIR,
        "licenseDirectory": LICENSE_DIR,
        "runtimeImports": runtime_imports,
        "runtimeExports": exports,
        "files": file_hashes(stage),
    }
    manifest["sdkId"] = manifest_id(manifest)
    write_json(stage / "manifest.json", manifest)
    return manifest


def write_json(path, value):
    path.write_bytes((json.dumps(value, indent=2, sort_keys=True) + "\n").encode("utf-8"))


def verify_manifest(stage, version, expected_id=None, product=PRODUCT):
    manifest = json.loads((stage / "manifest.json").read_bytes())
    files = file_hashes(stage)
    del files["manifest.json"]
    if (manifest["schemaVersion"] != "catgirl.graph-engine-sdk/1" or manifest["product"] != product
            or manifest["version"] != version or manifest["abiVersion"] != ABI_VERSION
            or manifest["platform"] != "win-x64" or manifest["configuration"] != "Release"
            or manifest["runtime"] != f"bin/{product}.dll" or manifest["importLibrary"] != f"lib/{product}.lib"
            or manifest["sdkId"] != manifest_id(manifest) or manifest["files"] != files
            or (expected_id is not None and manifest["sdkId"] != expected_id)):
        raise ValueError(f"Invalid or unexpected SDK package at {stage}")
    return manifest


def publish(stage, destination):
    try:
        stage.rename(destination)
    except OSError:
        if not destination.is_dir():
            raise
        if file_hashes(destination) != file_hashes(stage):
            raise ValueError(f"The validated package differs from the existing version at {destination}")


def place_candidate(stage, destination, backup):
    if not destination.exists():
        publish(stage, destination)
        return
    verify_manifest(destination, VERSION)
    if file_hashes(destination) == file_hashes(stage):
        return
    destination.rename(backup)
    try:
        stage.rename(destination)
    except OSError:
        backup.rename(destination)
        raise


def qualify(args, engine, stage, baseline, catalog, scratch):
    imports = validate_imports(args.dumpbin, stage / RUNTIME)
    exports = validate_abi(args.dumpbin, stage, baseline)
    consumer = validate_consumer(args, engine, stage, catalog, scratch / "consumer")
    return imports, exports, consumer


def build_candidate(args, engine, baseline, catalog, scratch, destination):
    source, source_id, source_hashes = snapshot_sources(engine, scratch)
    stage = scratch / "install"
    if args.stage_build:
        stage_sdk(args, source, args.stage_build, stage)
    else:
        install_sdk(args, source, scratch / "engine", stage)
    imports, exports, consumer = qualify(args, source, stage, baseline, catalog, scratch)
    if not args.stage_build:
        rebuilt = scratch / "rebuild-install"
        install_sdk(args, source, scratch / "rebuild-engine", rebuilt)
        differences = file_hashes(stage).items() ^ file_hashes(rebuilt).items()
        if differences:
            raise ValueError(f"The independent builds differ at {sorted({name for name, _ in differences})}")
    if file_hashes(source) != source_hashes:
        raise ValueError("A build changed the recorded source snapshot")
    manifest = write_manifest(stage, imports, exports)
    verify_manifest(stage, VERSION, manifest["sdkId"])
    write_json(scratch / "validation.json", {
        "status": "passed",
        "sdkId": manifest["sdkId"],
        "version": VERSION,
        "abiVersion": ABI_VERSION,
        "baselineSdkId": BASELINE_SDK_ID,
        "sourceId": source_id,
        "sourceInventory": "sources.json",
        "reproducible": not args.stage_build,
        "stagedBuild": str(args.stage_build) if args.stage_build else None,
        "runtimeImports": imports,
        "runtimeExports": exports,
        "files": manifest["files"],
        "graphSha256": GRAPH_SHA256,
        "consumer": consumer,
    })
    place_candidate(stage, destination, scratch / "previous-candidate")
    return manifest["sdkId"]


def promote(args, engine, baseline, catalog, scratch, candidate, destination):
    stage = scratch / "approved-install"
    shutil.copytree(candidate, stage)
    manifest = verify_manifest(stage, VERSION, args.promote)
    imports, exports, consumer = qualify(args, engine, stage, baseline, catalog, scratch)
    if imports != manifest["runtimeImports"] or exports != manifest["runtimeExports"]:
        raise ValueError("Approved candidate ABI differs from its manifest")
    verify_manifest(stage, VERSION, args.promote)
    write_json(scratch / "promotion.json", {
        "status": "passed",
        "sdkId": args.promote,
        "dllSha256": manifest["files"][RUNTIME],
        "manifestSha256": sha256((stage / "manifest.json").read_bytes()),
        "consumer": consumer,
    })
    publish(stage, destination)
    return args.promote


def main():
    if os.name != "nt":
        raise SystemExit("This package script requires Windows and an installed Visual Studio x64 toolchain")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cmake", help="Explicit path to cmake.exe")
    parser.add_argument("--dumpbin", help="Explicit path to the x64 dumpbin.exe")
    parser.add_argument("--generator", default="Visual Studio 18 2026", help="Installed Visual Studio CMake generator")
    operation = parser.add_mutually_exclusive_group()
    operation.add_argument("--promote", metavar="APPROVED_SDK_ID", help="Install an explicitly approved candidate by SDK ID")
    operation.add_argument("--stage-build", type=Path,
                           help=f"Stage an existing Release build under build/{BUILD_SCOPE}")
    args = parser.parse_args()
    args.cmake = args.cmake or tool_path("cmake.exe", r"Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe")
    args.dumpbin = args.dumpbin or tool_path("dumpbin.exe", r"VC\Tools\MSVC\**\bin\Hostx64\x64\dumpbin.exe")

    engine = Path(__file__).resolve().parents[1]
    package_root = engine.parent / "SDKs" / PRODUCT
    baseline = engine / "build" / BASELINE_SCOPE / "sdk-candidate"
    verify_manifest(baseline, BASELINE_VERSION, BASELINE_SDK_ID, BASELINE_PRODUCT)
    catalog = package_root / "catalogs" / CATALOG_VERSION
    if any(not (catalog / file).is_file() for file in CATALOG_FILES):
        raise SystemExit("Prepare the pinned 2.5.2 catalog first with package_catalog.py")
    build = engine / "build" / BUILD_SCOPE
    candidate = build / "sdk-candidate"
    if build.resolve() != build or candidate.resolve() != candidate or package_root.resolve() != package_root:
        raise ValueError("SDK build and install roots must resolve to their workspace paths")
    if not args.promote:
        validate_header(engine, VERSION)
    if args.stage_build:
        args.stage_build = args.stage_build.resolve(strict=True)
        if not args.stage_build.is_relative_to(build) or not (args.stage_build / "CMakeCache.txt").is_file():
            raise ValueError(f"The staged build must be a configured directory under build/{BUILD_SCOPE}")
    build.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="sdk-", dir=build))
    print(f"Build and validation directory: {scratch}", flush=True)
    if args.promote:
        destination = package_root / VERSION
        sdk_id = promote(args, engine, baseline, catalog, scratch, candidate, destination)
    else:
        destination = candidate
        sdk_id = build_candidate(args, engine, baseline, catalog, scratch, destination)
    print(f"Verified {PRODUCT} {VERSION} win-x64 Release: {sdk_id}")
    print(f"SDK package: {destination}")


if __name__ == "__main__":
    try:
        main()
    except ValueError as error:
        raise SystemExit(str(error)) from None
