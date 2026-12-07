"""Replay the portable fixture and test in-place connection updates through ABI 1."""

import argparse
from copy import deepcopy
import hashlib
import json
from math import exp, isclose, log
from pathlib import Path

from AbiTests import Engine, read
from CalibratedConnectionsTests import BROWSE, BRUCOS, CONNECTIONS, FORMAT, LANDSCAPE, PORTRAIT, SEATED, TURN_PAGE, edit, pair
from WeightedSelectionTests import RANK, READ, SAMPLE, SCENE, catalog_choice, loaded_module, open_catalog


FIXTURE = Path(__file__).with_name("fixtures") / "calibrated-connection-weight-edit.json"


def replay_fixture(api, catalog, fixture):
    draft = fixture["draft"]
    steps = {}
    evaluations = {}
    for step in fixture["steps"]:
        name, expected = step["id"], step["expected"]
        request = dict(step["request"])
        predecessor = step.get("usePreferencesFrom")
        if predecessor:
            request["preferences"] = json.loads(steps[predecessor]["serialized"])
        response = api.scene(catalog, CONNECTIONS, draft, request)
        assert (response["status"], response["revision"], response["reasons"]) == (
            expected["status"], expected["revision"], []), name
        steps[name] = response

        if "beforeScore" in expected:
            for stage in ("before", "after"):
                breakdown = response["preview"][stage]
                weight = expected[f"{stage}Score"]
                assert breakdown["score"] == weight, name
                assert breakdown["contributionCount"] == expected[f"{stage}ContributionCount"], name
                assert breakdown["penalty"] == max(-weight, 0), name
                assert breakdown["positiveAffinity"] == max(weight, 0), name
                assert [row["weight"] for row in breakdown["contributions"]] == (
                    [weight] if breakdown["contributionCount"] else []), name
            assert response["link"]["weight"] == expected["afterScore"]
        if request["operation"] in ("preview", "preview-update"):
            assert "preferences" not in response and "serialized" not in response, name
            continue

        document = json.loads(response["serialized"])
        assert document == response["preferences"] and document["revision"] == expected["revision"], name
        edges = document["edges"]
        if expected["savedWeight"] is None:
            assert edges == [] and response["link"]["weight"] is None and response["link"]["origin"] == "available"
        else:
            assert edges == [{"weight": expected["savedWeight"], "from": BROWSE["source"], "to": LANDSCAPE,
                              "scope": "actor-scene"}], name
        apply = api.scene(catalog, CONNECTIONS, draft, {"operation": "apply", "preferences": document})
        assert apply["status"] == "ok" and apply["serialized"] == response["serialized"], name
        rank_request = dict(fixture["rankRequest"], **apply["weightedOptions"])
        rank = api.scene(catalog, RANK, draft, rank_request)
        sample_request = dict(rank_request, **fixture["sampleParameters"])
        sample = api.scene(catalog, SAMPLE, draft, sample_request)
        assert sample == api.scene(catalog, SAMPLE, draft, sample_request), name
        assert rank["preferenceRevision"] == sample["preferenceRevision"] == expected["revision"], name
        assert rank["status"] == sample["status"] == "SAT", name
        ranked = {row["id"]: row["breakdown"] for row in rank["candidates"]}
        assert ranked == {row["id"]: row["breakdown"] for row in sample["candidates"]}, name
        assert ranked["portrait"]["score"] == 0 and ranked["portrait"]["contributionCount"] == 0, name
        assert ranked["landscape"]["score"] == expected["landscapeScore"], name
        assert ranked["landscape"]["contributionCount"] == expected["landscapeContributionCount"], name
        if request["operation"] == "update":
            assert response["preview"]["after"] == ranked["landscape"], name
            assert response["preview"]["before"] == evaluations[predecessor]["landscape"], name
        probability = {row["id"]: row["probability"] for row in sample["candidates"]}["landscape"]
        normal_beta = log(0.85 / 0.15)
        assert isclose(probability, 1 / (1 + exp(-normal_beta * expected["landscapeScore"])), abs_tol=1e-12), name
        evaluations[name] = {"portrait": ranked["portrait"], "landscape": ranked["landscape"],
                             "landscapeProbability": probability, "draws": sample["sampling"]["draws"]}

    assert steps["cancel"]["serialized"] == steps["create"]["serialized"]
    assert steps["previewCreate"]["preview"]["after"] == evaluations["create"]["landscape"]
    assert steps["previewUpdate"]["preview"] == steps["update"]["preview"]
    assert steps["previewUpdate"]["link"] == steps["update"]["link"]
    return {"steps": steps, "evaluations": evaluations}


def failure_tests(api, catalog, draft, saved):
    original = saved["preferences"]

    def call(request, context=draft, **checks):
        return api.scene(catalog, CONNECTIONS, context, request, **checks)

    def change(link=None, document=original, expected=original["revision"], next_revision="test-next", **extra):
        return dict(edit("update", link or pair(weight=.5), document, expected, next_revision), **extra)

    def rejected(request, status, reason, context=draft):
        response = call(request, context)
        assert response["status"] == status, response
        assert reason in {row["code"] for row in response["reasons"]}, response
        assert not {"preferences", "serialized", "weightedOptions", "preview"}.intersection(response)
        return response

    failures = {
        "staleRevision": rejected(change(expected="older"), "stale", "preference-revision-mismatch"),
        "staleCatalog": rejected(change(document=dict(original, catalogRef="sha256:" + "0" * 64)),
                                 "stale", "catalog-revision-mismatch"),
        "staleEndpoint": rejected(change(document=dict(original, edges=[dict(original["edges"][0], to="missing")])),
                                  "stale", "missing-preference-endpoint"),
        "importedOnly": rejected(change(link=pair(destination=PORTRAIT)), "missing", "missing-authored-preference"),
        "absent": rejected(change(document=None, expected=None), "missing", "missing-authored-preference"),
        "wrongScope": rejected(change(link=pair(scope="actor")), "missing", "missing-authored-preference"),
        "reverse": rejected(change(link=pair(source=LANDSCAPE, destination=BROWSE["source"]), owner=SCENE),
                            "missing", "missing-authored-preference"),
        "duplicateCreate": rejected(edit("save", pair(), original, original["revision"], "duplicate"),
                                    "duplicate", "duplicate-authored-preference"),
    }
    locked = deepcopy(draft)
    locked["scene"]["locks"] = ["attributes.format"]
    failures["locked"] = rejected(change(), "blocked", "locked-choice", locked)
    for name, link, status, reason in (
        ("seated", pair(destination=SEATED), "blocked", "camera-needs-seated-poses"),
        ("occupiedHands", pair(source=BRUCOS, destination=READ, scope="actor"),
         "blocked", "activity-hands-occupied-by-pose"),
        ("protected", pair(source=READ, destination=TURN_PAGE, scope="actor"),
         "blocked", "protected-catalog-relation"),
        ("unknown", pair(destination=catalog_choice("beachProps", "exp2-prop-parasol")),
         "unknown", "multiselect-assignment-outside-domain"),
    ):
        document = dict(original, edges=[{key: link[key] for key in ("from", "to", "scope", "weight")}])
        request = change(link=dict(link, weight=.5), document=document)
        failures[name] = rejected(request, status, reason)
        request.pop("nextRevision")
        rejected(dict(request, operation="preview-update"), status, reason)

    invalid = {
        "sameRevision": change(next_revision=original["revision"]),
        "missingNextRevision": change(next_revision=None),
        "missingWeight": change(link=pair(weight=None)),
        "nullWeight": change(link=dict(pair(), weight=None)),
        "stringWeight": change(link=pair(weight="0")),
        "booleanWeight": change(link=pair(weight=True)),
        "belowMinimum": change(link=pair(weight=-1.0001)),
        "aboveMaximum": change(link=pair(weight=1.0001)),
        "wrongOwner": change(owner=SCENE),
        "relativeDirection": change(link=dict(pair(), direction="outgoing")),
        "wrongType": change(link=dict(pair(), type="prefab-default")),
        "duplicateSavedRows": change(document=dict(original, edges=original["edges"] * 2)),
        "strayNextRevisionOnPreview": dict(change(), operation="preview-update"),
    }
    for request in invalid.values():
        call(request, expected=1)
    call(b"{", expected=2)
    assert call({"operation": "validate", "preferences": original})["serialized"] == saved["serialized"]
    return {"rejectedOperations": failures, "invalidArgumentCases": sorted(invalid), "malformedJsonStatus": 2}


def boundary_tests(api, catalog, draft, original):
    def call(request):
        return api.scene(catalog, CONNECTIONS, draft, request)

    revision = original["revision"]
    bounds = {}
    for weight in (-1, 1, original["edges"][0]["weight"]):
        update = call(edit("update", pair(weight=weight), original, revision, "boundary"))
        assert update["status"] == "ok" and update["revision"] == "boundary"
        assert update["preferences"]["edges"] == [dict(original["edges"][0], weight=weight)]
        assert update["preview"]["after"]["score"] == weight
        bounds[str(weight)] = update["preview"]

    return {"boundsAndSameWeight": bounds}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", type=Path)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("--version", default="0.1.0.5", help="Expected runtime product version")
    parser.add_argument("--fixture", type=Path, default=FIXTURE)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    api = Engine(args.dll)
    runtime = loaded_module(api, args.dll)
    assert api.abi_version() == 1 and api.version().data.decode("ascii") == args.version
    fixture = read(args.fixture)
    catalog = open_catalog(api, args.catalog)
    try:
        replay = replay_fixture(api, catalog, fixture)
        saved = replay["steps"]["create"]
        report = dict(replay, status="passed", runtime=str(runtime), runtimeSha256=hashlib.sha256(runtime.read_bytes()).hexdigest(),
                      fixtureSha256=hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
                      catalogRef=fixture["draft"]["catalogRef"], failures=failure_tests(api, catalog, fixture["draft"], saved),
                      limits=boundary_tests(api, catalog, fixture["draft"], saved["preferences"]))
    finally:
        api.catalog_release(catalog)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print("Four persisted revisions, detached previews, cancel, rank/sample explanations, revision failures and limits passed.")


if __name__ == "__main__":
    main()
