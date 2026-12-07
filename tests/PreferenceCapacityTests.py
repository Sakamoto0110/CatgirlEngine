"""Qualify the preference document limit through the weighted and connection ABIs."""

import argparse
from collections import Counter
import hashlib
import json
from math import ceil, isclose
from pathlib import Path
from statistics import median
from time import perf_counter_ns

from AbiTests import Engine, read, view
from CalibratedConnectionsTests import BROWSE, CONNECTIONS, LANDSCAPE, PORTRAIT, edit, pair
from WeightedSelectionTests import RANK, SAMPLE, alternative, attribute, catalog_choice, loaded_module, open_catalog, scene_draft


LIMIT = 1024
BYTE_LIMIT = 16 * 1024 * 1024
FILLER_PREFABS = ("idle", "brucos", "patinha", "cachecol", "ombro", "espreguicando", "aceno", "paz")
SAMPLE_OPTIONS = {"temperature": "normal", "seeds": [1, 64, 1, 123]}


def encode(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":")).encode("utf-8")


def raw_scene(api, catalog, operation, draft, request):
    return api.take(api.handle(api.scene_execute, catalog, operation, view(draft), view(request)))


def edge(link):
    return {key: link[key] for key in ("from", "to", "scope", "weight")}


def edge_weights(document):
    return {(row["scope"], row["from"], row["to"]): row["weight"] for row in document["edges"]}


def fixture_edges(api, catalog, draft):
    rows = [edge(pair(destination=PORTRAIT, weight=.75))]
    for prefab in FILLER_PREFABS:
        offset = 0
        while offset is not None:
            page = api.scene(catalog, CONNECTIONS, draft, dict(
                BROWSE, source=f"prefabs#/k:prefabs/id:{prefab}", scope="actor-scene", offset=offset, limit=32))
            offset = page["nextOffset"]
            for row in page["rows"]:
                if row["canAuthor"]:
                    rows.append(edge(dict(row, weight=.125)))
                    if len(rows) == LIMIT - 1:
                        return rows + [edge(pair()), edge(pair(destination=catalog_choice("format", "square"), weight=.25))]
    raise AssertionError("The catalog no longer supplies enough eligible fixtures across these prefab origins")


def preferences(draft, rows, revision):
    return {"schemaVersion": "catgirl.scene-preferences/1", "catalogRef": draft["catalogRef"],
            "revision": revision, "edges": rows}


def rank_request(document):
    return {"alternatives": [alternative(fmt, attribute("format", fmt)) for fmt in ("portrait", "landscape")],
            "preferences": document, "preferenceRevision": document["revision"]}


def assert_weighted(rank, sample, revision, landscape_weight=None):
    assert rank["status"] == sample["status"] == "SAT"
    assert rank["preferenceRevision"] == sample["preferenceRevision"] == revision
    assert rank["ranking"] == sample["ranking"] == ["portrait", "landscape"]
    breakdowns = {row["id"]: row["breakdown"] for row in rank["candidates"]}
    assert breakdowns == {row["id"]: row["breakdown"] for row in sample["candidates"]}
    landscape_score = landscape_weight if landscape_weight is not None else 0
    for name, weight, count in (("portrait", .75, 1), ("landscape", landscape_score, int(landscape_weight is not None))):
        breakdown = breakdowns[name]
        assert breakdown["score"] == weight and breakdown["contributionCount"] == count, breakdown
        assert [term["weight"] for term in breakdown["contributions"]] == ([weight] if count else [])
    draws = sample["sampling"]["draws"]
    assert [row["seed"] for row in draws] == SAMPLE_OPTIONS["seeds"] and draws[0] == draws[2]
    if landscape_weight == -.25:
        probabilities = {row["id"]: row["probability"] for row in sample["candidates"]}
        assert isclose(probabilities["portrait"], .85, abs_tol=1e-12)
    return breakdowns


def validate_sizes(api, catalog, draft, rows):
    results = {}
    for size in (128, 129, 1023, 1024, 1025):
        document = preferences(draft, rows[:size], f"capacity-{size}")
        rank = rank_request(document)
        sample = dict(rank, **SAMPLE_OPTIONS)
        validate = {"operation": "validate", "preferences": document}
        apply = dict(validate, operation="apply")
        update = edit("update", pair(destination=PORTRAIT, weight=.5), document, document["revision"], "changed")
        calls = ((RANK, rank), (SAMPLE, sample), (CONNECTIONS, validate), (CONNECTIONS, apply), (CONNECTIONS, update))
        if size > LIMIT:
            for operation, request in calls:
                api.scene(catalog, operation, draft, request, expected=1, message="Preference edge limit")
            results[size] = {"status": "CGE_INVALID_ARGUMENT", "operations": ["rank", "sample", "validate", "apply", "update"]}
            continue
        ranked, sampled, validated, applied, updated = (api.scene(catalog, op, draft, req) for op, req in calls)
        landscape = -.25 if size == LIMIT else None
        breakdowns = assert_weighted(ranked, sampled, document["revision"], landscape)
        assert validated["status"] == applied["status"] == updated["status"] == "ok"
        assert json.loads(validated["serialized"]) == validated["preferences"] == applied["weightedOptions"]["preferences"]
        assert edge_weights(validated["preferences"]) == edge_weights(document)
        assert len(updated["preferences"]["edges"]) == size and updated["preview"]["after"]["score"] == .5
        expected = edge_weights(document)
        expected[("actor-scene", BROWSE["source"], PORTRAIT)] = .5
        assert edge_weights(updated["preferences"]) == expected
        results[size] = {"status": "ok", "landscapeScore": breakdowns["landscape"]["score"],
                         "unchangedSiblingWeights": size - 1, "serializedBytes": len(validated["serialized"].encode())}
    return results


def lifecycle(api, catalog, draft, initial):
    def call(request):
        return api.scene(catalog, CONNECTIONS, draft, request)

    def change(operation, link, document, next_revision=None):
        return call(edit(operation, link, document, document["revision"], next_revision))

    last_preview = change("preview", pair(), initial)
    assert last_preview["status"] == "ok" and last_preview["preview"]["after"]["score"] == -.25
    assert "serialized" not in last_preview
    added = change("save", pair(), initial, "capacity-1024")
    full = json.loads(added["serialized"])
    assert len(full["edges"]) == LIMIT and added["status"] == "ok"
    target = ("actor-scene", BROWSE["source"], LANDSCAPE)
    assert edge_weights(full) == edge_weights(initial) | {target: -.25}
    other = pair(destination=catalog_choice("format", "square"), weight=.25)
    for operation, next_revision in (("preview", None), ("save", "too-many")):
        failed = change(operation, other, full, next_revision)
        assert failed["status"] == "blocked" and [reason["code"] for reason in failed["reasons"]] == ["preference-edge-limit"]
        assert "preferences" not in failed and "serialized" not in failed
    duplicate = change("save", pair(), full, "duplicate")
    assert duplicate["status"] == "duplicate" and "serialized" not in duplicate
    updated = change("update", pair(weight=.5), full, "capacity-updated")
    assert updated["status"] == "ok" and updated["revision"] == "capacity-updated"
    assert updated["preview"]["before"]["score"] == -.25 and updated["preview"]["after"]["score"] == .5
    updated_document = json.loads(updated["serialized"])
    assert len(updated_document["edges"]) == LIMIT and edge_weights(updated_document) == edge_weights(full) | {target: .5}
    removed = change("remove", pair(weight=None), updated_document, "capacity-reopened")
    reopened = call({"operation": "apply", "preferences": json.loads(removed["serialized"])})
    assert removed["status"] == reopened["status"] == "ok" and removed["serialized"] == reopened["serialized"]
    reopened_document = reopened["weightedOptions"]["preferences"]
    assert len(reopened_document["edges"]) == LIMIT - 1 and edge_weights(reopened_document) == edge_weights(initial)
    rank = rank_request(reopened_document)
    assert_weighted(api.scene(catalog, RANK, draft, rank), api.scene(catalog, SAMPLE, draft, dict(rank, **SAMPLE_OPTIONS)),
                    "capacity-reopened")
    replacement = change("save", other, reopened_document, "capacity-refilled")
    assert replacement["status"] == "ok" and len(replacement["preferences"]["edges"]) == LIMIT
    return full, {"appendStatus": added["status"], "fullCreateStatus": failed["status"], "fullDuplicateStatus": duplicate["status"],
                  "fullUpdatePreserved": LIMIT - 1, "removedAndReopened": len(reopened_document["edges"]),
                  "refilled": len(replacement["preferences"]["edges"]), "saveResponseBytes": len(encode(added))}


def invalid_documents(api, catalog, draft, full):
    first, *tail = full["edges"]
    cases = {"duplicate": [tail[0], *tail], "invalidWeight": [dict(first, weight=1.01), *tail],
             "invalidScope": [dict(first, scope="elsewhere"), *tail]}
    for name, rows in cases.items():
        document = dict(full, edges=rows)
        rank = rank_request(document)
        for operation, request in ((RANK, rank), (SAMPLE, dict(rank, **SAMPLE_OPTIONS)),
                                   (CONNECTIONS, {"operation": "validate", "preferences": document})):
            api.scene(catalog, operation, draft, request, expected=1)
    missing = dict(full, edges=[dict(first, to="catalog#/missing"), *tail])
    api.scene(catalog, RANK, draft, rank_request(missing), expected=1)
    result = api.scene(catalog, CONNECTIONS, draft, {"operation": "validate", "preferences": missing})
    assert result["status"] == "stale" and result["reasons"][0]["code"] == "missing-preference-endpoint"
    assert "serialized" not in result
    return sorted([*cases, "missingEndpoint"])


def bytes_tests(api, catalog, draft, document):
    rank = encode(rank_request(document))
    payload = encode(draft)
    for position in ("request", "draft"):
        draft_bytes = payload.ljust(BYTE_LIMIT) if position == "draft" else payload
        request_bytes = rank.ljust(BYTE_LIMIT) if position == "request" else rank
        assert api.scene(catalog, RANK, draft_bytes, request_bytes)["status"] == "SAT"
        api.scene(catalog, RANK, draft_bytes + (b" " if position == "draft" else b""),
                  request_bytes + (b" " if position == "request" else b""), expected=1, message="Invalid JSON input size")
    return {"maxInputBytesPerView": BYTE_LIMIT, "firstRejectedBytesPerView": BYTE_LIMIT + 1,
            "draftBytes": len(payload), "rankRequestBytes": len(rank),
            "sampleRequestBytes": len(encode(dict(rank_request(document), **SAMPLE_OPTIONS)))}


def check_baseline(api, catalog, baseline, baseline_catalog, draft, rows):
    result = {}
    for size in (128, 129):
        document = preferences(draft, rows[:size], f"baseline-{size}")
        rank = rank_request(document)
        requests = {"rank": (RANK, rank), "sample": (SAMPLE, dict(rank, **SAMPLE_OPTIONS)),
                    "validate": (CONNECTIONS, {"operation": "validate", "preferences": document}),
                    "update": (CONNECTIONS, edit("update", pair(destination=PORTRAIT, weight=.5), document,
                                                document["revision"], "baseline-edited"))}
        matched = {}
        for name, (op, request) in requests.items():
            candidate = raw_scene(api, catalog, op, draft, request)
            if size == 128:
                assert candidate == raw_scene(baseline, baseline_catalog, op, draft, request), name
                matched[name] = hashlib.sha256(candidate).hexdigest()
            else:
                baseline.scene(baseline_catalog, op, draft, request, expected=1, message="Preference edge limit")
        result[size] = matched if matched else {"candidate": "ok", "baseline": "CGE_INVALID_ARGUMENT", "operations": list(requests)}
    return result


def measure(api, catalog, draft, rows, repetitions):
    draft_bytes = encode(draft)
    cases = {}
    for size in (128, LIMIT):
        document = preferences(draft, [rows[0], rows[LIMIT - 1], *rows[1:size - 1]], f"benchmark-{size}")
        rank = rank_request(document)
        cases[size] = {"rank": (RANK, encode(rank)), "sample": (SAMPLE, encode(dict(rank, **SAMPLE_OPTIONS))),
                       "validate": (CONNECTIONS, encode({"operation": "validate", "preferences": document})),
                       "update": (CONNECTIONS, encode(edit("update", pair(weight=.5), document, document["revision"],
                                                           "benchmark-edited")))}
    report = {}
    for name in cases[128]:
        durations = {size: [] for size in cases}
        responses = {}
        for repetition in range(-4, repetitions):
            order = (128, LIMIT) if repetition % 2 == 0 else (LIMIT, 128)
            for size in order:
                operation, request = cases[size][name]
                started = perf_counter_ns()
                raw = raw_scene(api, catalog, operation, draft_bytes, request)
                elapsed_ms = (perf_counter_ns() - started) / 1e6
                if repetition >= 0:
                    durations[size].append(elapsed_ms)
                responses[size] = raw
        report[name] = {size: {"medianMs": median(values), "p95Ms": sorted(values)[ceil(.95 * len(values)) - 1],
                               "requestBytes": len(cases[size][name][1]), "responseBytes": len(responses[size])}
                        for size, values in durations.items()}
    return {"repetitionsPerSize": repetitions, "warmupsPerSize": 4, "operations": report}


def write_fixture(root, draft, document):
    root.mkdir(parents=True, exist_ok=True)
    rank = rank_request(document)
    artifacts = {"draft.json": draft, "preferences-1024.json": document, "rank-request.json": rank,
                 "sample-request.json": dict(rank, **SAMPLE_OPTIONS),
                 "update-request.json": edit("update", pair(weight=.5), document, document["revision"], "capacity-qa-edit")}
    for name, value in artifacts.items():
        (root / name).write_bytes(encode(value) + b"\n")
    return {name: {"sha256": hashlib.sha256((root / name).read_bytes()).hexdigest(),
                   "bytes": (root / name).stat().st_size} for name in artifacts}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", type=Path)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("--baseline-dll", type=Path)
    parser.add_argument("--fixture-output", type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--benchmark", type=int, default=0, metavar="REPETITIONS")
    args = parser.parse_args()
    assert args.benchmark >= 0
    api = Engine(args.dll)
    runtime = loaded_module(api, args.dll)
    assert api.abi_version() == 1 and api.version().data == b"0.1.0.5"
    draft = scene_draft(read(args.catalog / "manifest.json")["catalogRef"])
    with_catalog = open_catalog(api, args.catalog)
    try:
        rows = fixture_edges(api, with_catalog, draft)
        assert len(edge_weights({"edges": rows})) == LIMIT + 1
        full, operations = lifecycle(api, with_catalog, draft, preferences(draft, rows[:LIMIT - 1], "capacity-1023"))
        report = {"status": "passed", "runtime": str(runtime), "runtimeSha256": hashlib.sha256(runtime.read_bytes()).hexdigest(),
                  "catalogRef": draft["catalogRef"], "edgesPerSource": dict(Counter(row["from"] for row in full["edges"])),
                  "counts": validate_sizes(api, with_catalog, draft, rows), "lifecycle": operations,
                  "invalidDocuments": invalid_documents(api, with_catalog, draft, full),
                  "bytes": bytes_tests(api, with_catalog, draft, full)}
        if args.baseline_dll:
            baseline = Engine(args.baseline_dll)
            previous = loaded_module(baseline, args.baseline_dll)
            assert baseline.abi_version() == 1 and baseline.version().data == b"0.1.0.4"
            baseline_catalog = open_catalog(baseline, args.catalog)
            try:
                report["baseline004"] = {"runtime": str(previous), "sha256": hashlib.sha256(previous.read_bytes()).hexdigest(),
                                         "sizes": check_baseline(api, with_catalog, baseline, baseline_catalog, draft, rows)}
            finally:
                baseline.catalog_release(baseline_catalog)
        if args.fixture_output:
            report["fixture"] = write_fixture(args.fixture_output, draft, full)
        if args.benchmark:
            report["benchmark"] = measure(api, with_catalog, draft, rows, args.benchmark)
    finally:
        api.catalog_release(with_catalog)
    if args.report:
        args.report.write_bytes(json.dumps(report, indent=2, sort_keys=True).encode("utf-8") + b"\n")
    print("Preference counts 128/129/1023/1024/1025, create/update/reset, request byte limits, rank and sample passed.")


if __name__ == "__main__":
    main()
