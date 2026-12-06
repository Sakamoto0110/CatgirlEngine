# CatgirlGraphEngine roadmap

## Weighted compatibility for scene selection

- **Work ID** CGE-RM-001
- **Status** Planned
- **Owner** CatgirlGraphEngine

Let users prefer combinations that work well together while retaining unusual
but valid choices. A preference must never override a conflict or a lock.
This roadmap owns the scoring contract. The CLI, Explorer and Studio consume
the same decisions through the SDK.

### Starting point

The reference is catalog 2.5.2 with SDK 0.1.0.1 and ABI 1. Its graph contains
7,387 vertices, 13,266 edges and 93 dimensions. Every imported edge has weight
1.0, including structural edges. These values carry no preference judgments.
The [search implementation](src/ConfigurationSearch.cpp) shuffles branches
using a seed in sample mode. It does not rank results by compatibility.

Explorer commit `120e2cd` supplies the visual baseline. Cluster placement,
anchor routing, line density and manual link intensity are presentation or
authoring data. Changing the view must never change a scene's score.

### 1. Define the contract and pilot it on one choice

Start with `prefabs#/k:prefabs/id:mirror-selfie-full`. Review one vertex at a
time against the effective camera, framing, pose, hand use and prop choices.
Keep a rationale for each reviewed pair. Use a separate example of both hands
being unavailable while holding a book to exercise hard resource conflicts.

| Case | Required behavior |
| --- | --- |
| A hard rule forbids a combination | Reject it and return the rule that failed, regardless of score. |
| An unusual combination is physically valid | Keep it reachable with a lower preference. |
| A pair has no review | Treat it as neutral and distinguish it from an explicit review. |
| A choice is dormant or a field is locked | Score only effective choices and preserve the locked input. |

Specify a versioned preference set keyed by catalog identity, canonical choice
IDs and relevant scene or actor scope. Validate missing IDs, duplicates,
direction, numeric bounds and revision mismatches. Avoid counting an authored
preference twice through derived edges. Keep the existing catalog reproducible.

**First deliverable** A small reviewed table, input scenes and expected
decisions for the selfie, including a neutral case, a rare valid case and a
genuine conflict. Agree on the numeric scale, combination rule and sampling
policy against these examples before expanding the catalog.

### 2. Implement scoring and search in the DLL

Use the [constraint evaluator](src/Constraints.hpp) to decide feasibility.
Return the total score and a breakdown by contributing rule for valid scenes.
Keep unresolved cases explicit. Offer two distinct operations through the
[public API](include/CatgirlGraphEngine/CatgirlGraphEngine.h).

- **Rank** valid configurations. Use deterministic tie breaking and distinguish
  a proven optimum from the best result found before a limit or cancellation.
- **Sample** valid configurations reproducibly from a seed. Stronger preferences
  should win more often while low positive preferences remain reachable.

Keep existing query and count semantics intact. With preferences disabled,
preserve the legacy result, prompt and random draw sequence. Verify the two
operations against exhaustive enumeration on small independent fixtures.

### 3. Qualify the SDK and integrate the consumers

1. Package a separate SDK candidate and use CatgirlCLI to replay the pilot,
   inspect explanations and compare seeds, limits and cancellation offline.
2. Have CatgirlGraphExplorer display the effective selections, conflicts and
   score contributions. Distinguish relation type from preference strength.
   Use bounded brightness and screen-space width for strength. Keep semantic
   results accessible even when the overview draws fewer strands.
3. Connect Studio randomization to the same SDK. Preserve locks, NPC identity,
   outfit rules and legacy scenes. Record the seed, catalog and preference
   revision needed to reproduce a selection. Keep prompt composition in Studio.

### Acceptance before wider rollout

- Compare admissible sets and counts with the unweighted baseline. No hard
  conflict becomes valid. No low-scoring valid option becomes impossible.
- Confirm the expected ranking and per-rule explanations on the pilot.
  Replay fixed seeds and check observed sampling frequencies against the
  agreed policy over a documented set of seeds.
- Run the [search](tests/ConfigurationSearchTests.cpp), [ABI](tests/AbiTests.py)
  and [consumer parity](tests/ConsolidationTests.py) suites. Recheck the 808
  context cases, seven fixtures, 50 archived drafts and 80 historical rebases
  with preferences disabled.
- Verify that all consumers load the same SDK and preference revision.
  Compare cold start, interactive selection and bounded search on both catalogs.
  Run the Studio checks offline. Image generation is a separate evaluation.

Expand the reviewed set one vertex at a time only after the pilot passes.
The authoring interface, default weighting policy and larger catalog rollout
remain open decisions.
