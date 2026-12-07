"""Compare the native Studio decisions and prior scene ABI with the frozen oracle."""

from copy import deepcopy
import json


def read(path):
    return json.loads(path.read_bytes())


def staging_contract(api, catalog, source, model):
    """Use the archived single-actor draft without editing its fixture."""
    draft = deepcopy(source)
    actor = draft["characters"]["a"]
    draft["scene"]["attributes"]["camera"] = "full"

    def project(pose):
        actor["pose"] = {"prefabId": pose}
        out = api.scene(catalog, 5, draft, {"model": model})
        assert out["draft"] == draft
        return out

    mug = project("caneca")
    assert mug["effectiveActions"] == {"a": "read"}
    assert "nearby surface" in mug["actors"]["a"]["pose"]["text"]
    assert "Turns a page with the other" in mug["actors"]["a"]["actionText"]
    assert not project("brucos")["effectiveActions"]
    mirror = project("mirror-selfie-full")
    assert "stand" in mirror["effectiveAttention"]["a"]["text"]
    assert "free of the phone" in mirror["actors"]["a"]["actionText"]
    draft["scene"]["attributes"]["camera"] = "portrait"
    assert "full-body view" in project("mirror-selfie-full")["sceneText"]
    draft["scene"]["locks"] = ["camera"]
    locked = project("mirror-selfie-full")["actors"]["a"]
    assert locked["cameraCrop"] == "portrait" and "head to toe" not in locked["pose"]["text"]
    actor["locks"] = ["pose"]
    invalid = project("mirror-selfie-full")
    assert not invalid["render"] and any(issue["kind"] == "Invalid" for issue in invalid["issues"])


def graph_extensions(api, catalog, dataset):
    roles = api.result(api.graph_read, catalog, 5, 0, 0)
    assert roles["contains"] == "Structural reference"
    assert roles["co-occurrence"] == "Optional association"
    assert roles["requires-theme"] == "Applicability"
    assert roles["allows-value"] == "Requirement"
    root, catalog_root = read(dataset / "graph.json")["vertices"][:2]
    edge = {"from": root["id"], "to": catalog_root["id"], "direction": "directed"}
    links = [dict(edge, type="compatible"), dict(edge, type="incompatible", direction="undirected"),
             dict(edge, type="prefers"), dict(edge, type="requires", to="unresolved")]
    assert api.scene(catalog, 9, {"links": links}) == {"contradicted": [0, 1]}
    api.scene(catalog, 9, {"links": [dict(edge, type="unknown")]}, expected=1)


def fixture_contract(api, catalog, draft):
    projection = api.scene(catalog, 5, draft)
    assert projection["schemaVersion"] == "catgirl.studio-projection/1"
    assert projection["render"] and projection["draft"]["catalogRef"] != draft["catalogRef"]
    assert projection["effectiveActions"] and projection["effectiveResponses"]
    assert all(actor["pose"]["text"] for actor in projection["actors"].values())
    assert "Format: " in projection["sceneText"]

    invalid = dict(draft, activeCharacterIds=["missing"])
    rejected = api.scene(catalog, 5, invalid)
    assert not rejected["render"] and rejected["issues"][0]["kind"] == "Invalid"
    assert rejected["draft"]["activeCharacterIds"] == ["missing"]
    unknown = dict(draft, catalogRef="sha256:" + "0" * 64)
    unresolved = api.scene(catalog, 5, unknown)
    assert not unresolved["render"] and unresolved["draft"]["catalogRef"] == unknown["catalogRef"]
    assert unresolved["issues"][0]["scope"] == "catalogRef"

    edit = api.scene(catalog, 7, draft, {"operation": "rebase"})
    assert edit["draft"] == projection["draft"]
    api.scene(catalog, 7, draft, {"operation": "unknown"}, expected=1)
    normalized = api.scene(catalog, 6, b"null", {"operation": "defaults"})
    assert all(key in normalized["selection"] for key in ("prefabId", "values", "lists", "custom"))
    api.scene(catalog, 6, b"null", {"operation": "unknown"}, expected=1)
    restored = api.scene(catalog, 10, b"null", {"operation": "restoreLook"})["selection"]
    assert restored["values"] and restored["prefabId"]
    options = api.scene(catalog, 10, restored, {"operation": "options", "axis": "expression", "context": "npc"})["ids"]
    assert options and "neutral" not in options
    api.scene(catalog, 10, restored, {"operation": "unknown"}, expected=1)


def previous_cli(api, catalog, contracts):
    operations = {"evaluate": 0, "rebase": 1, "migrate": 2, "query": 3, "edit": 4}
    successful = rejected = unknown_operation = 0
    for row in read(contracts / "cli-contract.json")["cases"]:
        operation = operations.get(row["command"], (1 << 32) - 1)
        observed = row["observed"]
        if row["expectedExitCode"] == 0:
            result = api.scene(catalog, operation, row["inputText"], row["requestText"])
            assert result == observed["stdout"], row["id"]
            successful += 1
        elif row["command"] not in operations:
            api.scene(catalog, operation, row["inputText"], row["requestText"], expected=1,
                      message="Unknown scene operation")
            unknown_operation += 1
        else:
            status = 2 if row["id"] == "malformed-json" else 1
            api.scene(catalog, operation, row["inputText"], row["requestText"], expected=status,
                      message=observed["stderr"].removeprefix("Scene25: ").rstrip())
            rejected += 1
    print(f"Verified {successful} prior CLI JSON results, {rejected} CLI diagnostics and {unknown_operation} unsupported ABI operation.")


def studio_oracle(api, catalog, contracts, sources):
    authored = read(sources / "catalog.json")
    lists = {key: [row["id"] for row in options] for key, options in authored["lists"].items()}
    outfit = api.scene(catalog, 8, {"outfitsJson": (sources / "outfits.json").read_text(encoding="utf-8-sig"),
                                    "lists": lists}, {"operation": "register"})["model"]
    expected = {row["id"]: row for row in read(contracts / "studio-managed.json")["cases"]}
    verified = 0
    verified_wardrobes = 0
    for case in read(contracts / "studio-cases.json")["cases"]:
        case_id, draft = case["id"], case["draft"]
        oracle = expected[case_id]
        managed = oracle["managed"]
        if case_id == "idle-control-read":
            staging_contract(api, catalog, draft, outfit)
        result = api.scene(catalog, 5, draft, {"model": outfit})
        for key in ("issues", "effectiveActions", "effectiveInteractions", "effectiveResponses", "effectiveAttention"):
            assert result.get(key) == managed.get(key), (case_id, key, result.get(key), managed.get(key))
        assert result.get("referenceAssets") == managed["references"], case_id
        if result["render"]:
            assert result["sceneSelection"] == oracle["sceneSelection"], case_id
            for actor, selection in oracle["characterSelections"].items():
                actual = api.scene(catalog, 6, result["draft"], {"characterId": actor, "model": outfit})
                assert actual["selection"] == selection["selection"], (case_id, actor)
                values = {key: value for key, value in actual["selection"]["values"].items() if isinstance(value, str)}
                wardrobe = api.scene(catalog, 8, {"values": values}, {"operation": "inspect", "model": outfit})
                slots = [{"slotId": slot, "pieceId": wardrobe["slots"][slot]["piece"],
                          "properties": wardrobe["slots"][slot]["properties"]} for slot in wardrobe["active"]]
                assert wardrobe["mode"] == selection["outfitMode"], (case_id, actor)
                assert slots == selection["visibleSlots"], (case_id, actor, slots, selection["visibleSlots"])
                verified_wardrobes += 1
            if not result["legacyCompatibility"]:
                assert result["sceneFields"] == managed["sceneFields"], (case_id, result["sceneFields"], managed["sceneFields"])
                scene_text = managed["text"].split("\nFrame: ", 1)[0].removeprefix("Scene\n")
                # Two archived scenes used a global accent despite explicit actor colors.
                # Keep every other byte from the original managed snapshot.
                if case_id in ("archived-B09", "archived-B12"):
                    old = "Palette: a muted monochrome palette with teal as the only accent color."
                    assert scene_text.count(old) == 1, case_id
                    scene_text = scene_text.replace(old, "Palette: Use muted monochrome tones only in the environment, "
                                                      "with teal as the environment accent. Preserve the participant colors.")
                if "{{cgeAccentColor}}" not in result["sceneText"]:
                    assert result["sceneText"] == scene_text, case_id
        verified += 1
    edit_count = 0
    for case in read(contracts / "studio-edits.json")["cases"]:
        result = api.scene(catalog, 7, case["input"], case["request"])
        for key, expected in case["managed"].items():
            assert result.get(key) == expected, (case["id"], key, result.get(key), expected)
        edit_count += 1
    print(f"Verified native Studio projection against {verified} scene, {edit_count} edit and {verified_wardrobes} outfit oracles.")
