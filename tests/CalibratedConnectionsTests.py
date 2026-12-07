"""Exercise connection browsing and detached revision edits through the C ABI."""

import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path
from time import perf_counter

from AbiTests import Engine, read
from WeightedSelectionTests import (RANK, READ, SCENE, SELFIE, alternative, attribute,
                                    catalog_choice, loaded_module, open_catalog, scene_draft)


CONNECTIONS = 13
FORMAT = "catalog#/k:vars/k:format"
PORTRAIT = catalog_choice("format", "portrait")
LANDSCAPE = catalog_choice("format", "landscape")
SEATED = catalog_choice("camera", "exp2-seated-editorial")
BRUCOS = "prefabs#/k:prefabs/id:brucos"
TURN_PAGE = "scene25#/k:action2/id:turn-page"
BROWSE = {"operation": "browse", "source": SELFIE, "owner": "a"}


def pair(source=SELFIE, destination=LANDSCAPE, scope="actor-scene", weight=-.25):
    return {"from": source, "to": destination, "scope": scope, "direction": "directed",
            "type": "preference", **({"weight": weight} if weight is not None else {})}


def edit(operation, link, preferences=None, revision=None, next_revision=None):
    request = {"operation": operation, "owner": "a", "link": link, "expectedRevision": revision}
    if preferences is not None:
        request["preferences"] = preferences
    if next_revision is not None:
        request["nextRevision"] = next_revision
    return request


def format_scores(api, catalog, draft, **options):
    alternatives = [alternative(fmt, attribute("format", fmt)) for fmt in ("portrait", "landscape")]
    scored = api.scene(catalog, RANK, draft, dict(options, alternatives=alternatives))
    assert scored["status"] == "SAT"
    return {row["id"]: row["breakdown"]["score"] for row in scored["candidates"]}


def browse_tests(api, catalog, draft):
    def browse(**filters):
        return api.scene(catalog, CONNECTIONS, draft, dict(BROWSE, **filters))

    defaults = browse(view="relations", type="prefab-default")
    assert defaults["total"] == 4
    assert {row["destination"] for row in defaults["rows"]} == {
        PORTRAIT, catalog_choice("background", "exp2-dressing-mirror"),
        catalog_choice("gaze", "exp2-downward-soft"), catalog_choice("camera", "full"),
    }
    assert all(row["origin"] == "imported" and row["eligibility"] == "read-only"
               and row["weight"] is None and not row["canAuthor"] for row in defaults["rows"])
    structure = browse(view="relations", type="contains", direction="incoming")
    assert structure["total"] == 1 and structure["rows"][0]["origin"] == "imported"

    start = perf_counter()
    first = browse(limit=1)
    elapsed_ms = (perf_counter() - start) * 1000
    assert len(first["rows"]) == 1 and first["total"] > 7
    assert sum(group["count"] for group in first["groups"]) == first["total"]
    pages = [browse(axis=FORMAT, scope="actor-scene", offset=offset, limit=2) for offset in (0, 2, 4, 6)]
    assert [page["nextOffset"] for page in pages] == [2, 4, 6, None]
    rows = [row for page in pages for row in page["rows"]]
    assert all(page["total"] == 7 and page["groups"][0]["count"] == 7 for page in pages)
    assert len({row["destination"] for row in rows}) == 7 and all(row["canAuthor"] for row in rows)
    assert browse(axis=FORMAT, offset=100)["rows"] == []
    filtered = browse(axis=FORMAT, query="LANDSCAPE", direction="outgoing", type="preference")
    assert filtered["total"] == 1 and filtered["rows"][0]["to"] == LANDSCAPE
    assert filtered["rows"][0]["origin"] == "available" and filtered["rows"][0]["weight"] is None
    assert not browse(axis=FORMAT, direction="undirected")["rows"]

    incoming_request = {"operation": "browse", "source": LANDSCAPE, "owner": SCENE,
                        "direction": "incoming", "scope": "actor-scene", "query": "mirror-selfie-full"}
    incoming = api.scene(catalog, CONNECTIONS, draft, incoming_request)
    assert incoming["total"] == 1 and incoming["rows"][0]["from"] == SELFIE
    assert incoming["rows"][0]["direction"] == "incoming" and incoming["rows"][0]["canAuthor"]
    multitarget = deepcopy(draft)
    multitarget["characters"]["b"] = deepcopy(draft["characters"]["a"])
    multitarget["activeCharacterIds"].append("b")
    unknown = api.scene(catalog, CONNECTIONS, multitarget, incoming_request)
    assert unknown["rows"][0]["eligibility"] == "unknown" and not unknown["rows"][0]["canAuthor"]
    explicit = api.scene(catalog, CONNECTIONS, multitarget, dict(incoming_request, actor="b"))
    assert explicit["rows"][0]["canAuthor"]
    undirected = api.scene(catalog, CONNECTIONS, draft, {
        "operation": "browse", "source": catalog_choice("background", "cafe"), "owner": SCENE,
        "view": "relations", "direction": "undirected", "type": "co-occurrence", "query": "waist",
    })
    assert undirected["total"] >= 1
    assert all(row["direction"] == "undirected" and not row["canAuthor"] for row in undirected["rows"])
    return {"defaults": defaults, "structure": structure, "formatPages": pages, "search": filtered,
            "firstPage": {"total": first["total"], "groups": len(first["groups"]), "elapsedMilliseconds": elapsed_ms},
            "incoming": incoming, "ambiguousActor": unknown, "explicitActor": explicit,
            "undirected": undirected}


def editing_tests(api, catalog, draft):
    def call(request, current=draft):
        return api.scene(catalog, CONNECTIONS, current, request)

    baseline = {"portrait": 0.0, "landscape": 0.0}
    assert format_scores(api, catalog, draft) == baseline
    input_digest = hashlib.sha256(json.dumps(draft, sort_keys=True).encode()).hexdigest()
    raw_defaults = call(dict(BROWSE, view="relations", type="prefab-default"))
    manual = {"links": [{"from": "dataset", "to": "catalog#", "type": "compatible", "direction": "directed"}]}
    overlay_before = api.scene(catalog, 9, manual, {})

    preview = call(edit("preview", pair()))
    assert preview["status"] == "ok" and preview["revision"] is None
    assert preview["preview"]["before"]["score"] == 0.0 and preview["preview"]["after"]["score"] == -.25
    assert preview["preview"]["after"]["contributionCount"] == 1
    assert "preferences" not in preview and preview["link"]["weight"] == -.25
    assert call(edit("preview", pair())) == preview
    cancelled = call({"operation": "cancel"})
    assert cancelled["status"] == "cancelled" and cancelled["preferences"] is None
    assert format_scores(api, catalog, draft) == baseline

    saved = call(edit("save", pair(), next_revision="pilot-1"))
    document = saved["preferences"]
    assert saved["status"] == "ok" and saved["revision"] == "pilot-1" and saved["link"]["origin"] == "override"
    assert not saved["link"]["canAuthor"] and saved["link"]["weight"] == -.25
    assert json.loads(saved["serialized"]) == document and len(document["edges"]) == 1
    validate = call({"operation": "validate", "preferences": json.loads(saved["serialized"])})
    apply = call({"operation": "apply", "preferences": json.loads(validate["serialized"])})
    assert apply["serialized"] == saved["serialized"] == validate["serialized"]
    assert format_scores(api, catalog, draft, **apply["weightedOptions"]) == {"portrait": 0.0, "landscape": -.25}
    target = call(dict(BROWSE, axis=FORMAT, query="landscape", preferences=document))["rows"][0]
    assert target["origin"] == "override" and target["eligibility"] == "eligible"
    assert not target["canAuthor"]
    separate = call(dict(BROWSE, view="relations", type="preference", preferences=document))
    assert separate["total"] == 1 and separate["rows"][0]["origin"] == "override"

    duplicate = call(edit("save", pair(), document, "pilot-1", "pilot-2"))
    assert duplicate["status"] == "duplicate" and "preferences" not in duplicate
    stale_edit = call(edit("save", pair(), document, None, "pilot-2"))
    assert stale_edit["status"] == "stale" and stale_edit["reasons"][0]["code"] == "preference-revision-mismatch"
    catalog_change = dict(document, catalogRef="sha256:" + "0" * 64)
    stale_catalog = call({"operation": "apply", "preferences": catalog_change})
    assert stale_catalog["status"] == "stale" and "weightedOptions" not in stale_catalog
    missing_id = deepcopy(document)
    missing_id["edges"][0]["to"] = "catalog#/deleted-choice"
    stale_id = call({"operation": "validate", "preferences": missing_id})
    assert stale_id["status"] == "stale" and stale_id["reasons"][0]["code"] == "missing-preference-endpoint"

    cancelled_saved = call({"operation": "cancel", "preferences": document})
    assert cancelled_saved["status"] == "cancelled" and cancelled_saved["serialized"] == saved["serialized"]
    removed = call(edit("remove", pair(weight=None), document, "pilot-1", "pilot-2"))
    assert removed["status"] == "ok" and removed["link"]["origin"] == "available"
    assert removed["preferences"]["edges"] == [] and removed["revision"] == "pilot-2"
    empty = call({"operation": "apply", "preferences": removed["preferences"]})
    assert format_scores(api, catalog, draft, **empty["weightedOptions"]) == baseline
    absent = call(edit("remove", pair(weight=None), removed["preferences"], "pilot-2", "pilot-3"))
    assert absent["status"] == "missing"

    override_a_default = call(edit("save", pair(destination=PORTRAIT, weight=.25), next_revision="default-1"))
    assert override_a_default["link"]["importedTypes"] == ["prefab-default"]
    restored = call(edit("remove", pair(destination=PORTRAIT, weight=None),
                         override_a_default["preferences"], "default-1", "default-2"))
    assert restored["link"]["origin"] == "imported" and restored["link"]["weight"] is None
    assert call(dict(BROWSE, view="relations", type="prefab-default")) == raw_defaults
    assert api.scene(catalog, 9, manual, {}) == overlay_before
    assert hashlib.sha256(json.dumps(draft, sort_keys=True).encode()).hexdigest() == input_digest
    return {"preview": preview, "cancelled": cancelled, "saved": saved, "applied": apply, "duplicate": duplicate,
            "staleEdit": stale_edit, "staleCatalog": stale_catalog, "staleEndpoint": stale_id,
            "removed": removed, "restoredDefault": restored,
            "afterApply": format_scores(api, catalog, draft, **apply["weightedOptions"]),
            "afterRemove": format_scores(api, catalog, draft, **empty["weightedOptions"]),
            "overlayUnchanged": True}


def eligibility_tests(api, catalog, draft):
    def call(request, current=draft):
        return api.scene(catalog, CONNECTIONS, current, request)

    seated = call(edit("save", pair(destination=SEATED), next_revision="blocked"))
    assert seated["status"] == "blocked" and "preferences" not in seated
    assert [reason["code"] for reason in seated["reasons"]] == ["camera-needs-seated-poses"]
    blocked = call(edit("preview", pair(source=BRUCOS, destination=READ, scope="actor")))
    assert blocked["status"] == "blocked" and "preview" not in blocked
    assert any(reason["code"] == "activity-hands-occupied-by-pose" for reason in blocked["reasons"])
    protected = call(edit("save", pair(source=READ, destination=TURN_PAGE, scope="actor"), next_revision="structural"))
    assert protected["status"] == "blocked" and protected["link"]["eligibility"] == "read-only"
    assert protected["reasons"][0]["code"] == "protected-catalog-relation"
    locked = deepcopy(draft)
    locked["scene"]["locks"] = ["attributes.format"]
    unchangeable = call(edit("preview", pair()), locked)
    assert unchangeable["status"] == "blocked" and unchangeable["reasons"][0]["code"] == "locked-choice"
    prop = catalog_choice("beachProps", "exp2-prop-parasol")
    unknown = call(edit("preview", pair(destination=prop)))
    assert unknown["status"] == "unknown"
    assert unknown["reasons"][0]["code"] == "multiselect-assignment-outside-domain"
    beach = deepcopy(draft)
    beach["scene"]["attributes"].update(background="exp2-beach-white", beachProps=["exp2-prop-parasol"])
    known = call(edit("preview", pair(destination=prop)), beach)
    assert known["status"] == "ok" and known["preview"]["after"]["score"] == -.25

    for key, value in (("limit", 33), ("offset", -1), ("direction", "reverse")):
        api.scene(catalog, CONNECTIONS, draft, dict(BROWSE, **{key: value}), expected=1)
    api.scene(catalog, CONNECTIONS, draft, edit("preview", pair(weight=-1.1)), expected=1)
    api.scene(catalog, CONNECTIONS, dict(draft, catalogRef="sha256:" + "0" * 64), BROWSE, expected=4)
    return {"seated": seated, "occupiedHands": blocked, "protectedRelation": protected,
            "lockedChoice": unchangeable, "unselectedMultiselect": unknown, "selectedMultiselect": known}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", type=Path)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("--version", default="0.2.0.0", help="Expected runtime product version")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    api = Engine(args.dll)
    identity = loaded_module(api, args.dll)
    assert api.abi_version() == 1 and api.version().data.decode("ascii") == args.version
    catalog = open_catalog(api, args.catalog)
    reference = read(args.catalog / "manifest.json")["catalogRef"]
    draft = scene_draft(reference)
    try:
        report = {
            "status": "passed", "catalogRef": reference, "runtime": str(identity),
            "runtimeSha256": hashlib.sha256(identity.read_bytes()).hexdigest(),
            "browse": browse_tests(api, catalog, draft), "edits": editing_tests(api, catalog, draft),
            "eligibility": eligibility_tests(api, catalog, draft),
        }
    finally:
        api.catalog_release(catalog)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print("Connections browse, edit, stale validation and weighted replay passed.")


if __name__ == "__main__":
    main()
