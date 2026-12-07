"""Test bounded, native weighted selection against the licensed catalog and ABI."""

import argparse
from collections import Counter
from copy import deepcopy
import ctypes as c
from fractions import Fraction
import hashlib
from itertools import product
import json
import math
import os
from pathlib import Path

from AbiTests import Engine, read, view


RANK = 11
SAMPLE = 12
SCENE = "$scene"
SELFIE = "prefabs#/k:prefabs/id:mirror-selfie-full"
ACTION_AXIS = "scene25#/k:actions"
READ = f"{ACTION_AXIS}/id:read"
TARGETS = {"low": .98, "normal": .85, "high": .65, "chaos": .50}
REPLAY_SEEDS = [0, 1, 20261206, 2**64 - 1, 20261206]


def catalog_choice(axis, value):
    return f"catalog#/k:vars/k:{axis}/k:options/id:{value}"


def attribute(axis, value, owner=SCENE):
    return {"owner": owner, "axis": f"catalog#/k:vars/k:{axis}", "value": catalog_choice(axis, value)}


def action(reading):
    return {"owner": "a", "axis": ACTION_AXIS, "value": READ if reading else None}


def alternative(identifier, *assignments):
    return {"id": identifier, "assignments": list(assignments)}


def review(to, weight, scope="actor-scene", source=SELFIE):
    return {"from": source, "to": to, "scope": scope, "weight": weight}


def request(draft, alternatives, edges=None):
    result = {"alternatives": alternatives}
    if edges is not None:
        revision = "native-mirror-selfie-experiment-1"
        result.update(preferenceRevision=revision, preferences={
            "schemaVersion": "catgirl.scene-preferences/1", "catalogRef": draft["catalogRef"],
            "revision": revision, "edges": edges,
        })
    return result


def scene_draft(reference):
    return {
        "schemaVersion": "catgirl.scene-draft/1", "catalogRef": reference,
        "scene": {"attributes": {"camera": "full", "background": "exp2-dressing-mirror", "format": "portrait"}},
        "characters": {"a": {"attributes": {"species": "catgirl", "expression": "neutral", "gaze": "exp2-downward-soft"},
                             "pose": {"prefabId": "mirror-selfie-full"}}},
        "activeCharacterIds": ["a"], "interactions": [],
    }


def loaded_module(api, path):
    if os.name != "nt":
        return path.resolve()
    kernel = c.WinDLL("kernel32", use_last_error=True)
    module_name = kernel.GetModuleFileNameW
    module_name.argtypes = [c.c_void_p, c.POINTER(c.c_wchar), c.c_uint32]
    module_name.restype = c.c_uint32
    buffer = c.create_unicode_buffer(32768)
    size = module_name(api.dll._handle, buffer, len(buffer))
    assert 0 < size < len(buffer)
    actual = Path(buffer.value).resolve()
    assert actual == path.resolve(), (path, actual)
    return actual


def open_catalog(api, data):
    return api.handle(api.catalog_open, *(view((data / n).read_bytes()) for n in ("manifest.json", "graph.json", "scene25.json")))


def choice_rows(result):
    return {row["id"]: row for row in result["candidates"]}


def close(value, expected):
    assert math.isclose(value, float(expected), rel_tol=0, abs_tol=1e-12), (value, expected)


def assert_score(row, expected):
    assert row["status"] == "eligible", row
    close(row["breakdown"]["score"], expected)


def oracle_score(weights_by_dimension):
    # Use exact rational arithmetic on the fixture's independently known effective reviews.
    means = [sum((max(w, 0) for w in weights), Fraction(0)) / len(weights) for weights in weights_by_dimension]
    positive = sum(means) / len(means) if means else Fraction(0)
    negatives = sorted((-w for weights in weights_by_dimension for w in weights if w < 0), reverse=True)
    maximum = negatives[0] if negatives else Fraction(0)
    extra = sum(w * w for w in negatives[1:])
    headroom = 2 - maximum
    return positive - maximum - headroom * extra / (headroom + extra)


def calibration(api, catalog, draft, pair, samples):
    ranked = api.scene(catalog, RANK, draft, pair)
    assert ranked["ranking"] == ["portrait", "landscape"] and ranked["best"] == "portrait"
    candidates = choice_rows(ranked)
    assert_score(candidates["portrait"], .75)
    assert_score(candidates["landscape"], -.25)
    seeds = list(range(samples))
    frequencies = {}
    for mode, target in TARGETS.items():
        query = dict(pair, temperature=mode, seeds=seeds)
        result = api.scene(catalog, SAMPLE, draft, query)
        draws = result["sampling"]["draws"]
        assert [row["seed"] for row in draws] == seeds
        assert all(row["id"] in candidates for row in draws)
        count = sum(row["id"] == "portrait" for row in draws)
        close(choice_rows(result)["portrait"]["probability"], target)
        close(choice_rows(result)["landscape"]["probability"], 1 - target)
        assert abs(count - samples * target) < 5 * math.sqrt(samples * target * (1 - target))
        query = dict(pair, temperature=mode, seeds=REPLAY_SEEDS)
        again = api.scene(catalog, SAMPLE, draft, query)
        shuffled = dict(query, alternatives=query["alternatives"][::-1],
                        preferences=dict(query["preferences"], edges=query["preferences"]["edges"][::-1]))
        assert again == api.scene(catalog, SAMPLE, draft, shuffled)
        replay_draws = again["sampling"]["draws"]
        assert replay_draws[2] == replay_draws[4]
        if mode == "chaos":
            flipped = deepcopy(query)
            for edge in flipped["preferences"]["edges"]:
                edge["weight"] *= -1
            alternate = api.scene(catalog, SAMPLE, draft, flipped)
            assert alternate["ranking"] != again["ranking"]
            assert alternate["sampling"] == again["sampling"]
        frequencies[mode] = {"expectedPortraitShare": target, "portraitDraws": count,
                             "landscapeDraws": samples - count, "replay": replay_draws}
    return frequencies


def exhaustive(api, catalog, draft, edges, evaluator, evaluator_catalog):
    alternatives = []
    expected = {}
    original_diagnostics = {}
    for fmt, reading, camera in product(("portrait", "landscape"), (False, True),
                                         ("full", "exp2-seated-editorial")):
        identifier = f"{fmt}.{'read' if reading else 'plain'}.{camera}"
        alternatives.append(alternative(identifier, attribute("format", fmt), action(reading), attribute("camera", camera)))
        candidate = deepcopy(draft)
        candidate["scene"]["attributes"].update(format=fmt, camera=camera)
        if reading:
            candidate["characters"]["a"]["action"] = {"actionId": "read"}
        evaluated = evaluator.scene(evaluator_catalog, 0, candidate)
        original_diagnostics[identifier] = evaluated["diagnostics"]
        effective = evaluated["effectiveScene"]
        valid = effective["scene"]["attributes"].get("camera") == camera and (
            not reading or effective["characters"]["a"].get("action") == {"actionId": "read"})
        if valid:
            weights = [[Fraction(".75" if fmt == "portrait" else "-.25")]]
            if reading:
                weights.append([Fraction("-.9")])
            expected[identifier] = oracle_score(weights)

    result = api.scene(catalog, RANK, draft, request(draft, alternatives, edges))
    assert result["status"] == "SAT" and result["complete"]
    assert len(expected) == 4 and len(result["candidates"]) == 8
    assert result["ranking"] == sorted(expected, key=lambda name: (-expected[name], name))
    for row in result["candidates"]:
        assert row["diagnostics"] == original_diagnostics[row["id"]]
        if row["id"] in expected:
            assert_score(row, expected[row["id"]])
        else:
            assert row["status"] == "blocked" and row["breakdown"] is None
            assert row["reasons"] == [{"code": "camera-needs-seated-poses", "owner": SCENE,
                                       "field": "attributes.camera", "state": "inapplicable"}]
    return result


def rare_reading(api, catalog, draft, edges, samples):
    options = request(draft, [alternative("plain", action(False)), alternative("reading", action(True))], edges)
    reading_score = oracle_score([[Fraction(".75")], [Fraction("-.9")]])
    loss = float(Fraction(".75") - reading_score)
    frequencies = {}
    for mode, target in TARGETS.items():
        result = api.scene(catalog, SAMPLE, draft, dict(options, temperature=mode, seeds=list(range(samples))))
        reading = choice_rows(result)["reading"]
        assert_score(reading, reading_score)
        expected = .5 if mode == "chaos" else 1 / (1 + math.exp(loss * math.log(target / (1 - target))))
        close(reading["probability"], expected)
        count = sum(row["id"] == "reading" for row in result["sampling"]["draws"])
        assert 0 < count < samples and abs(count - samples * expected) < 5 * math.sqrt(samples * expected * (1 - expected))
        frequencies[mode] = {"expectedReadingShare": expected, "readingDraws": count, "plainDraws": samples - count}
    return frequencies


def controls(api, catalog, draft, pair, edges, formats):
    report = {}
    all_formats = [alternative(fmt, attribute("format", fmt)) for fmt in formats]
    extended = api.scene(catalog, SAMPLE, draft, dict(request(draft, all_formats, edges), seeds=REPLAY_SEEDS))
    assert len(formats) == 7 and extended["status"] == "SAT" and len(extended["ranking"]) == 7
    assert all(row["probability"] > 0 for row in extended["candidates"])
    report["sevenFormats"] = extended

    neutral = request(draft, pair["alternatives"])
    for mode in TARGETS:
        result = api.scene(catalog, SAMPLE, draft, dict(neutral, temperature=mode, seeds=REPLAY_SEEDS))
        assert result["preferenceRevision"] is None and result["ranking"] == ["landscape", "portrait"]
        for row in result["candidates"]:
            assert_score(row, 0)
            assert row["probability"] == .5 and not row["breakdown"]["contributions"]
    for fmt in ("portrait", "landscape"):
        locked = deepcopy(draft)
        locked["scene"]["attributes"]["format"] = catalog_choice("format", fmt)
        locked["scene"]["locks"] = ["format" if fmt == "portrait" else "attributes.format"]
        for mode in TARGETS:
            result = api.scene(catalog, SAMPLE, locked, dict(pair, temperature=mode, seeds=REPLAY_SEEDS))
            assert result["ranking"] == [fmt]
            assert all(row["id"] == fmt for row in result["sampling"]["draws"])
            assert any(reason["code"] == "locked-choice" for row in result["candidates"] for reason in row["reasons"])
        report[f"locked-{fmt}"] = result

    reading = [alternative("plain", attribute("format", "landscape"), action(False)),
               alternative("reading", attribute("format", "landscape"), action(True))]
    gaze = catalog_choice("gaze", "exp2-downward-soft")
    gaze_review = review(gaze, .5, "actor")
    reading_request = request(draft, reading, edges + [gaze_review])
    result = api.scene(catalog, RANK, draft, reading_request)
    rows = choice_rows(result)
    assert any(row["to"] == gaze for row in rows["plain"]["breakdown"]["contributions"])
    assert not any(row["to"] == gaze for row in rows["reading"]["breakdown"]["contributions"])
    assert any(row["code"] == "directed-attention-replaces-gaze" for row in rows["reading"]["diagnostics"])
    assert_score(rows["reading"], oracle_score([[Fraction("-.25")], [Fraction("-.9")]]))
    report["suppressedGaze"] = result

    with_action_lock = deepcopy(draft)
    with_action_lock["characters"]["a"]["action"] = {"actionId": "read"}
    with_action_lock["characters"]["a"]["locks"] = ["action.actionId"]
    result = api.scene(catalog, SAMPLE, with_action_lock, dict(reading_request, temperature="chaos", seeds=REPLAY_SEEDS))
    assert result["ranking"] == ["reading"] and choice_rows(result)["plain"]["reasons"][0]["code"] == "locked-choice"
    assert all(row["id"] == "reading" for row in result["sampling"]["draws"])
    report["lockedAction"] = result

    occupied = deepcopy(draft)
    occupied["characters"]["a"]["pose"]["prefabId"] = "brucos"
    result = api.scene(catalog, SAMPLE, occupied, dict(reading_request, temperature="chaos", seeds=REPLAY_SEEDS))
    row = choice_rows(result)["reading"]
    assert row["status"] == "blocked" and row["probability"] is None
    assert any(issue["code"] == "activity-hands-occupied-by-pose" for issue in row["diagnostics"])
    assert all(row["id"] == "plain" for row in result["sampling"]["draws"])
    report["occupiedHands"] = result
    only_reading = dict(reading_request, alternatives=reading[1:], seeds=REPLAY_SEEDS)
    blocked = api.scene(catalog, SAMPLE, occupied, only_reading)
    assert blocked["status"] == "UNSAT" and blocked["complete"] and not blocked["sampling"]["draws"]
    report["allBlocked"] = blocked

    occupied["characters"]["a"]["action"] = {"actionId": "read"}
    occupied["characters"]["b"] = deepcopy(occupied["characters"]["a"])
    occupied["activeCharacterIds"].append("b")
    result = api.scene(catalog, RANK, occupied, request(occupied, [alternative("both")], edges))
    rows = result["candidates"][0]
    assert [reason["owner"] for reason in rows["reasons"]] == ["a", "b"]
    assert [diag["code"] for diag in rows["diagnostics"]] == ["activity-hands-occupied-by-pose"] * 2
    report["reasonsKeepDistinctActors"] = result

    two_locked_fields = deepcopy(draft)
    two_locked_fields["scene"]["locks"] = ["attributes.format", "attributes.camera"]
    different = alternative("different", attribute("format", "landscape"), attribute("camera", "fullabove"))
    result = api.scene(catalog, RANK, two_locked_fields, request(two_locked_fields, [different], edges))
    assert {reason["field"] for reason in result["candidates"][0]["reasons"]} == {
        "attributes.camera", "attributes.format"}
    assert all(reason["code"] == "locked-choice" for reason in result["candidates"][0]["reasons"])
    report["reasonsKeepDistinctFields"] = result

    locked_gaze = deepcopy(draft)
    locked_gaze["characters"]["a"]["locks"] = ["attributes.gaze"]
    result = api.scene(catalog, RANK, locked_gaze, reading_request)
    assert result["ranking"] == ["plain"]
    assert any(issue["code"] == "activity-attention-conflicts-with-gaze"
               for issue in choice_rows(result)["reading"]["diagnostics"])
    report["lockedGaze"] = result

    # Two negative reviews are effective in the same real draft, including the -1 boundary.
    extreme_edges = [review(catalog_choice("format", "landscape"), -1.0), review(READ, -.9, "actor")]
    result = api.scene(catalog, RANK, draft, request(draft, reading, extreme_edges))
    extreme = choice_rows(result)["reading"]
    assert_score(extreme, oracle_score([[Fraction(-1)], [Fraction("-.9")]]))
    close(extreme["breakdown"]["remainingSquares"], .81)
    assert extreme["breakdown"]["contributionCount"] == 2 and extreme["breakdown"]["score"] < -1
    tie_max = [review(catalog_choice("format", "landscape"), -1.0), review(READ, -1.0, "actor")]
    result_tie = api.scene(catalog, RANK, draft, request(draft, reading, tie_max))
    assert_score(choice_rows(result_tie)["reading"], -1.5)
    report["extreme"] = result
    report["equalMaximum"] = result_tie

    # Exercise the three denominators with real scene multiselect choices.
    beach = deepcopy(draft)
    beach["scene"]["attributes"].update(background="exp2-beach-white",
        beachProps=["exp2-prop-parasol", "exp2-prop-lounger"])
    parasol = catalog_choice("beachProps", "exp2-prop-parasol")
    lounger = catalog_choice("beachProps", "exp2-prop-lounger")
    beach_edges = [edges[0], review(parasol, .8), review(lounger, .2),
                   review(parasol, 0, source=catalog_choice("expression", "neutral"))]
    result = api.scene(catalog, RANK, beach, request(beach, [alternative("beach")], beach_edges))
    assert_score(result["candidates"][0], .525)
    assert result["candidates"][0]["breakdown"]["contributionCount"] == 4
    absent = api.scene(catalog, RANK, beach, request(beach, [alternative("beach")], beach_edges[:-1]))
    assert_score(absent["candidates"][0], .625)
    assert absent["candidates"][0]["breakdown"]["contributionCount"] == 3
    report["hierarchyExplicitZero"] = result
    report["hierarchyAbsent"] = absent

    distinct = deepcopy(draft)
    distinct["characters"]["b"] = deepcopy(distinct["characters"]["a"])
    second = distinct["characters"]["b"]
    second["pose"]["prefabId"] = "idle"
    second["attributes"]["idlePose"] = "neutral"
    second["action"] = {"actionId": "read"}
    distinct["activeCharacterIds"].append("b")
    candidates = request(distinct, [alternative("two-actors")], edges)
    result = api.scene(catalog, RANK, distinct, candidates)
    row = result["candidates"][0]
    assert_score(row, .75)
    assert [edge["fromOwner"] for edge in row["breakdown"]["contributions"]] == ["a"]
    report["scopeDoesNotCrossActors"] = result
    second["pose"]["prefabId"] = "mirror-selfie-full"
    result = api.scene(catalog, RANK, distinct, candidates)
    row = result["candidates"][0]
    assert_score(row, -.525)
    assert {(edge["fromOwner"], edge["toOwner"]) for edge in row["breakdown"]["contributions"]} == {
        ("a", SCENE), ("b", SCENE), ("b", "b")}
    report["scopeDistinctActorInstances"] = result

    unknown = deepcopy(draft)
    unknown["characters"]["a"]["attributes"]["gaze"] = "unresolved-value"
    result = api.scene(catalog, SAMPLE, unknown, dict(pair, seeds=REPLAY_SEEDS))
    assert result["status"] == "UNKNOWN" and not result["complete"] and not result["sampling"]["draws"]
    assert result["best"] is None and all(row["probability"] is None for row in result["candidates"])
    report["unknown"] = result
    return report


def validation(api, catalog, draft, pair):
    checked = []

    def rejected(name, change, *, status=1, operation=RANK, change_draft=None):
        options = deepcopy(pair)
        change(options)
        candidate = deepcopy(draft)
        if change_draft:
            change_draft(candidate)
        api.scene(catalog, operation, candidate, options, expected=status)
        checked.append(name)

    rejected("schema", lambda o: o["preferences"].update(schemaVersion="catgirl.scene-preferences/2"))
    rejected("draft-schema", lambda o: None,
             change_draft=lambda d: d.update(schemaVersion="catgirl.scene-draft/2"))
    rejected("revision", lambda o: o.update(preferenceRevision="different"))
    rejected("missing-revision", lambda o: o.pop("preferenceRevision"))
    rejected("preference-catalog", lambda o: o["preferences"].update(catalogRef="sha256:" + "0" * 64), status=4)
    rejected("draft-catalog", lambda o: None, status=4,
             change_draft=lambda d: d.update(catalogRef="sha256:" + "0" * 64))
    rejected("unknown-choice", lambda o: o["preferences"]["edges"][0].update(to="no-such-id"))
    rejected("wrong-axis", lambda o: o["alternatives"][0]["assignments"][0].update(value=READ))
    rejected("wrong-owner", lambda o: o["alternatives"][0]["assignments"][0].update(owner="a"))
    rejected("weight", lambda o: o["preferences"]["edges"][0].update(weight=1.01))
    rejected("direction", lambda o: o["preferences"]["edges"][0].update(
        **{"from": catalog_choice("format", "portrait"), "to": SELFIE}))
    rejected("scope", lambda o: o["preferences"]["edges"][0].update(scope="actor"))
    rejected("duplicate-edge", lambda o: o["preferences"]["edges"].append(o["preferences"]["edges"][0]))
    rejected("duplicate-alternative", lambda o: o["alternatives"].append(dict(o["alternatives"][0], id="alias")))
    rejected("duplicate-slot", lambda o: o["alternatives"][0]["assignments"].extend(o["alternatives"][0]["assignments"]))
    rejected("different-slots", lambda o: o["alternatives"][0].update(assignments=[]))
    rejected("provided-score", lambda o: o["alternatives"][0].update(score=1.0))
    rejected("negative-seed", lambda o: o.update(seeds=[-1]), operation=SAMPLE)
    rejected("invalid-temperature", lambda o: o.update(temperature="cold"), operation=SAMPLE)
    return checked


def legacy_parity(api, catalog, baseline, baseline_catalog, draft):
    checks = [(0, None)]
    for mode in ("find", "enumerate", "sample", "count"):
        checks.append((3, {"mode": mode, "owner": SCENE, "seed": 20261206,
                           "scopes": [{"field": "attributes.format", "values": ["portrait", "landscape"]}]}))
    for operation, options in checks:
        candidate = api.take(api.handle(api.scene_execute, catalog, operation, view(draft), view(options)))
        old = baseline.take(baseline.handle(baseline.scene_execute, baseline_catalog, operation, view(draft), view(options)))
        assert candidate == old, (operation, options)
    baseline.scene(baseline_catalog, RANK, draft, {}, expected=1, message="Unknown scene operation")
    return len(checks)


def historical_parity(api, catalog, baseline, baseline_catalog, index_path, current_reference):
    index = read(index_path)
    workspace = Path(__file__).resolve().parents[2]
    batch = workspace / index["source"]
    rebases = []
    for item in index["items"]:
        document = (batch / item["manifest"]).read_bytes()
        assert hashlib.sha256(document).hexdigest() == item["manifestSha256"]
        draft = json.loads(document)["draft"]
        assert draft["catalogRef"] == item["draftCatalogRef"] == index["catalogRef"]
        candidate = api.take(api.handle(api.scene_execute, catalog, 1, view(draft), view()))
        expected = baseline.take(baseline.handle(baseline.scene_execute, baseline_catalog, 1, view(draft), view()))
        assert candidate == expected and json.loads(candidate)["catalogRef"] == current_reference
        rebases.append({"id": item["id"], "resultSha256": hashlib.sha256(candidate).hexdigest()})
    assert len(rebases) == index["cases"] == 80
    return rebases


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", type=Path)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("--baseline-dll", type=Path)
    parser.add_argument("--historical-index", type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--samples", type=int, default=4096)
    parser.add_argument("--version", default="0.2.0.0", help="Expected runtime product version")
    args = parser.parse_args()
    if args.historical_index and not args.baseline_dll:
        parser.error("--historical-index requires --baseline-dll")
    assert 1000 <= args.samples <= 50000
    api = Engine(args.dll)
    identity = loaded_module(api, args.dll)
    assert api.abi_version() == 1 and api.version().data == args.version.encode("ascii")
    catalog = open_catalog(api, args.catalog)
    baseline = Engine(args.baseline_dll) if args.baseline_dll else api
    baseline_identity = loaded_module(baseline, args.baseline_dll) if args.baseline_dll else None
    baseline_catalog = open_catalog(baseline, args.catalog) if args.baseline_dll else catalog
    reference = read(args.catalog / "manifest.json")["catalogRef"]
    draft = scene_draft(reference)
    graph = read(args.catalog / "graph.json")
    formats = [row["sourceId"] for dimension in graph["dimensions"] if dimension["name"] == "catalog.format"
               for row in dimension["choices"]]
    edges = [review(catalog_choice("format", "portrait"), .75), review(catalog_choice("format", "landscape"), -.25),
             review(READ, -.9, "actor")]
    pair = request(draft, [alternative(fmt, attribute("format", fmt)) for fmt in ("portrait", "landscape")], edges)
    try:
        report = {
            "result": "passed", "catalogRef": reference, "seedRange": [0, args.samples - 1],
            "runtime": str(identity), "runtimeSha256": hashlib.sha256(identity.read_bytes()).hexdigest(),
            "baselineRuntime": str(baseline_identity) if baseline_identity else None,
            "fixture": {"draft": draft, "request": pair},
            "calibration": calibration(api, catalog, draft, pair, args.samples),
            "rareReading": rare_reading(api, catalog, draft, edges, args.samples),
            "exhaustiveOracle": exhaustive(api, catalog, draft, edges, baseline, baseline_catalog),
            "controls": controls(api, catalog, draft, pair, edges, formats),
            "rejectedInputs": validation(api, catalog, draft, pair),
        }
        if args.baseline_dll:
            report["legacyByteComparisons"] = legacy_parity(api, catalog, baseline, baseline_catalog, draft)
        if args.historical_index:
            report["historicalRebases"] = historical_parity(
                api, catalog, baseline, baseline_catalog, args.historical_index, reference)
    finally:
        api.catalog_release(catalog)
        if args.baseline_dll:
            baseline.catalog_release(baseline_catalog)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(f"Weighted ABI checks passed on {reference}; {args.samples} seeds per mode.")


if __name__ == "__main__":
    main()
