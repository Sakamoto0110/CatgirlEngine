"""Exercise the public C ABI using memory inputs and independently retained evidence."""

import argparse
import ctypes as c
from copy import deepcopy
from pathlib import Path
import json

from ConsolidationTests import fixture_contract, graph_extensions, previous_cli, studio_oracle


class Utf8(c.Structure):
    _fields_ = [("data", c.c_char_p), ("size", c.c_uint64)]


def view(value=None):
    if value is None:
        return Utf8()
    if isinstance(value, str):
        value = value.encode()
    elif not isinstance(value, bytes):
        value = json.dumps(value, ensure_ascii=False).encode()
    return Utf8(value, len(value))


def read(path):
    return json.loads(path.read_bytes())


class Engine:
    def __init__(self, path):
        self.dll = c.CDLL(str(path.resolve()))
        handle = c.c_void_p
        out = c.POINTER(handle)
        u32, u64 = c.c_uint32, c.c_uint64
        self.bind("abi_version", u32)
        self.bind("version", Utf8)
        self.bind("buffer_view", Utf8, handle)
        self.bind("buffer_release", None, handle)
        self.bind("catalog_open", u32, Utf8, Utf8, Utf8, out, out)
        self.bind("catalog_release", None, handle)
        self.bind("graph_read", u32, handle, u32, u64, u64, out, out)
        self.bind("constraints_open", u32, handle, out, out)
        self.bind("constraints_release", None, handle)
        self.bind("constraints_read", u32, handle, u64, u64, out, out)
        self.bind("constraints_toggle", u32, handle, Utf8, Utf8, Utf8, c.POINTER(u32), out)
        self.bind("search_open", u32, handle, handle, Utf8, out, out)
        self.bind("scene_search_open", u32, handle, Utf8, Utf8, out, out)
        self.bind("search_release", None, handle)
        self.bind("search_read", u32, handle, out, out)
        self.bind("search_advance", u32, handle, u32, c.POINTER(u32), out)
        self.bind("search_cancel", u32, handle, out)
        self.bind("scene_execute", u32, handle, u32, Utf8, Utf8, out, out)

    def bind(self, name, result, *arguments):
        method = getattr(self.dll, "cge_v1_" + name)
        method.argtypes = arguments
        method.restype = result
        setattr(self, name, method)

    def take(self, buffer):
        try:
            result = self.buffer_view(buffer)
            return c.string_at(result.data, result.size)
        finally:
            self.buffer_release(buffer)

    def checked(self, function, *args, expected=0, message=None):
        error = c.c_void_p()
        status = function(*args, c.byref(error))
        diagnostic = self.take(error).decode() if error else ""
        assert status == expected, (function.__name__, status, expected, diagnostic)
        assert bool(diagnostic) == bool(expected), (function.__name__, diagnostic)
        if message is not None:
            assert message in diagnostic, diagnostic

    def handle(self, function, *args, expected=0, message=None):
        target = c.c_void_p()
        self.checked(function, *args, c.byref(target), expected=expected, message=message)
        assert bool(target) == (expected == 0)
        return target

    def result(self, function, *args, expected=0, message=None):
        target = self.handle(function, *args, expected=expected, message=message)
        return json.loads(self.take(target)) if target else None

    def scene(self, catalog, operation, draft, request=None, expected=0, message=None):
        return self.result(self.scene_execute, catalog, operation, view(draft), view(request),
                           expected=expected, message=message)

    def advance(self, search, milliseconds):
        done = c.c_uint32()
        self.checked(self.search_advance, search, milliseconds, c.byref(done))
        return bool(done.value)

    def finish(self, search):
        for _ in range(10_000):
            if self.advance(search, 2):
                return self.result(self.search_read, search)
        raise AssertionError("A search did not finish")


CURRENT = "sha256:a910cbc66238b0e4b7bda8e8320a3f7bd7a78934edbba78e98dc6f7d50b44d1c"
HISTORICAL = "sha256:e88208bc86440b2305c102bbbc92f6ba26e3d421c130e3e8295b9877e9d51fdb"
REV_251 = "sha256:06d7d284938c7115796d4ff76045318b692bd0d4c303eadba8e32e99430a667e"
UNKNOWN = "sha256:" + "0" * 64


def graph_contract(api, catalog, path):
    graph = read(path)
    metadata = api.result(api.graph_read, catalog, 0, 0, 0)
    assert metadata["catalogRef"] == CURRENT
    assert metadata["statistics"] == graph["statistics"]
    assert tuple(metadata["statistics"][key] for key in ("vertices", "edges", "dimensions")) == (7387, 13266, 93)
    assert api.result(api.graph_read, catalog, 4, 0, 0) == graph["layout"]
    assert "layout" not in metadata and metadata["root"] == graph["root"]
    for kind, name in enumerate(("vertices", "edges", "dimensions"), 1):
        rows = graph[name]
        for start in range(0, len(rows), 500):
            assert api.result(api.graph_read, catalog, kind, start, 500) == rows[start:start + 500]
        assert api.result(api.graph_read, catalog, kind, len(rows), 1) == []
        api.result(api.graph_read, catalog, kind, len(rows) + 1, 1, expected=1)
    prefabs = next(row for row in graph["dimensions"] if row["name"] == "prefabs.selection")
    assert prefabs["enumeratedCardinality"] == 105
    assert any(row["sourceId"] == "mirror-selfie-full" for row in prefabs["choices"])
    print("Verified every normalized graph row and all layout hints, including 105 prefab choices.")


def configuration_contract(api, catalog):
    session = api.handle(api.constraints_open, catalog)
    try:
        before = api.result(api.constraints_read, session, 0, 1000)
        axis = "catalog#/k:vars/k:hairColor"
        option = axis + "/k:options/id:honey"
        domain = next(row for row in before["domains"] if row["axis"] == axis)
        changed = c.c_uint32()
        api.checked(api.constraints_toggle, session, view(axis), view(), view(option), c.byref(changed))
        after = api.result(api.constraints_read, session, domain["index"], 1)
        assert changed.value == 1 and after["revision"] == before["revision"] + 1
        assert any(row["value"] == option and row["selected"] for row in after["domains"][0]["options"])
        request = {"scopes": [{"axis": axis}], "mode": "count"}
        search = api.handle(api.search_open, catalog, session, view(request))
        try:
            api.checked(api.constraints_toggle, session, view(axis), view(), view(option), c.byref(changed))
            result = api.finish(search)
            assert result["countExact"] and result["effectiveCount"] == "1", result
        finally:
            api.search_release(search)
        request = {"scopes": [{"axis": axis}], "mode": "enumerate"}
        search = api.handle(api.search_open, catalog, None, view(request))
        try:
            assert not api.advance(search, 0)
            assert api.result(api.search_read, search)["states"] == 0
            api.checked(api.search_cancel, search)
            api.checked(api.search_cancel, search)
            assert api.advance(search, 0)
            assert api.result(api.search_read, search)["stop"] == "Cancelled"
        finally:
            api.search_release(search)
    finally:
        api.constraints_release(session)


def scene_contract(api, catalog, draft, legacy):
    old = deepcopy(draft)
    old["scene"]["targets"]["format"] = {"kind": "character", "id": "b"}
    old["scene"]["locks"] = ["attributes.format"]
    for old_ref in (draft["catalogRef"], REV_251):
        old["catalogRef"] = old_ref
        rebased = api.scene(catalog, 1, old)
        assert rebased["catalogRef"] == CURRENT
        assert rebased["scene"]["attributes"]["composition"] == "wallpaper-right"
        assert rebased["scene"]["targets"]["composition"] == old["scene"]["targets"]["format"]
        assert "attributes.composition" in rebased["scene"]["locks"]
    old["scene"]["attributes"]["composition"] = "free"
    assert api.scene(catalog, 1, old)["scene"] == old["scene"]
    del old["scene"]["attributes"]["composition"]
    old["catalogRef"] = HISTORICAL
    assert api.scene(catalog, 1, old) == {**old, "catalogRef": CURRENT}
    old["catalogRef"] = UNKNOWN
    assert api.scene(catalog, 1, old) == old
    assert any(item["code"] == "catalog-revision-mismatch" for item in api.scene(catalog, 0, old)["diagnostics"])
    api.scene(catalog, 4, old, {"operation": "rename", "characterId": "a", "alias": "Sofía 猫"}, expected=4)
    renamed = api.scene(catalog, 4, draft, {"operation": "rename", "characterId": "a", "alias": "Sofía 猫"})
    assert renamed["draft"]["characters"]["a"]["alias"] == "Sofía 猫" and renamed["report"] is None
    migrated = api.scene(catalog, 2, legacy, {"characterId": "imported", "sourceCatalogRef": UNKNOWN})
    assert migrated["activeCharacterIds"] == ["imported"]
    assert migrated["legacy"] == {"source": legacy, "compatibility": True, "sourceCatalogRef": UNKNOWN}

    request = {"owner": "$scene", "mode": "enumerate", "scopes": [
        {"field": "attributes.composition", "values": ["free", "centered", "balanced"]},
        {"field": "attributes.format", "values": ["landscape", "portrait"]},
    ]}
    blocking = api.scene(catalog, 3, draft, request)
    assert blocking["status"] == "SAT" and len(blocking["witnesses"]) > 1, blocking
    search = api.handle(api.scene_search_open, catalog, view(draft), view(request))
    try:
        assert not api.advance(search, 0)
        assert api.result(api.search_read, search)["status"] == "Pending"
        assert api.finish(search) == blocking
    finally:
        api.search_release(search)
    search = api.handle(api.scene_search_open, catalog, view(draft), view(request))
    try:
        api.checked(api.search_cancel, search)
        assert api.result(api.search_read, search)["stop"] == "Cancelled"
    finally:
        api.search_release(search)
    print("Verified UTF-8, migration, revision policy, constraint snapshots and both incremental search paths.")


def effective_snapshot(result):
    scene = result["effectiveScene"]
    characters, interactions = scene["characters"], scene["interactions"]
    return {
        "active": scene["activeCharacterIds"],
        "actions": {key: row["action"]["actionId"] for key, row in characters.items() if "action" in row},
        "interactions": {key: row["typeId"] for key, row in interactions.items()},
        "responses": {key: row["response"]["typeId"] for key, row in interactions.items() if "response" in row},
        "attention": {
            key: row["actorContext"]["attention"] for key, row in characters.items()
            if "attention" in row.get("actorContext", {})
        },
    }


def archived_studio_parity(api, catalog, evidence):
    names = "zero", "one", "two", "three", "conflict", "legacy-migrated", "locked-covered"
    for name in names:
        result = api.scene(catalog, 0, (evidence / f"{name}.json").read_bytes())
        expected = read(evidence / f"{name}-effective.json")
        actual = effective_snapshot(result)
        assert all(actual[key] == expected[key] for key in actual if key in expected), name
        assert result["counts"]["storedCharacters"] == expected["stored"], name
    archived = read(evidence / "replay-251-offline.json")["cases"]
    for row in archived:
        snapshot = row["result"]
        draft = json.loads(snapshot["document"])
        effective = effective_snapshot(api.scene(catalog, 0, draft))
        assert effective == {
            "active": draft["activeCharacterIds"], "actions": snapshot["effectiveActions"],
            "interactions": snapshot["effectiveInteractions"], "responses": snapshot["effectiveResponses"],
            "attention": snapshot["effectiveAttention"],
        }, row["id"]
    print(f"Verified {len(names)} historical Studio fixtures and {len(archived)} archived drafts through the DLL.")


def main():
    parser = argparse.ArgumentParser()
    for item in ("dll", "dataset", "fixtures"):
        parser.add_argument(item, type=Path)
    parser.add_argument("evidence", nargs="?", type=Path)
    parser.add_argument("--consolidation-contracts", type=Path)
    parser.add_argument("--studio-sources", type=Path)
    parser.add_argument("--version", default="0.1.0.5", help="Expected runtime product version")
    args = parser.parse_args()
    dll, dataset, fixtures = args.dll, args.dataset, args.fixtures
    api = Engine(dll)
    assert api.abi_version() == 1 and api.version().data == args.version.encode("ascii")
    manifest, graph, rules = [(dataset / name).read_bytes() for name in ("manifest.json", "graph.json", "scene25.json")]
    catalog = api.handle(api.catalog_open, view(manifest), view(graph), view(rules))
    draft, legacy = (read(fixtures / name) for name in ("scene.json", "legacy.json"))
    try:
        graph_contract(api, catalog, dataset / "graph.json")
        configuration_contract(api, catalog)
        scene_contract(api, catalog, draft, legacy)
        api.handle(api.catalog_open, view(manifest), view(graph + b" "), view(rules), expected=3)
        api.handle(api.catalog_open, view(manifest), view(graph), view(rules + b" "), expected=3)
        api.handle(api.catalog_open, view(manifest), view(b"{"), view(rules), expected=2)
        api.scene(catalog, 0, b'{"duplicate":1,"duplicate":2}', expected=1)
        if args.evidence:
            archived_studio_parity(api, catalog, args.evidence)
        wrong_owner = {"owner": 1, "scopes": [{"field": "attributes.hairColor"}]}
        output = c.c_void_p()
        api.checked(api.scene_execute, catalog, 3, view(draft), view(wrong_owner), c.byref(output),
                    expected=1, message="[json.exception.type_error.302]")
        assert not output
        graph_extensions(api, catalog, dataset)
        fixture_contract(api, catalog, draft)
        if args.consolidation_contracts:
            studio_oracle(api, catalog, args.consolidation_contracts, args.studio_sources)
            previous_cli(api, catalog, args.consolidation_contracts)
    finally:
        api.catalog_release(catalog)

    catalog = api.handle(api.catalog_open, view(), view(graph), view())
    try:
        api.scene(catalog, 0, draft, expected=3)
        assert api.scene(catalog, 9, {"links": []}) == {"contradicted": []}
        session = api.handle(api.constraints_open, catalog)
    finally:
        api.catalog_release(catalog)
    try:
        assert api.result(api.constraints_read, session, 0, 1)["domains"]
    finally:
        api.constraints_release(session)


if __name__ == "__main__":
    main()
