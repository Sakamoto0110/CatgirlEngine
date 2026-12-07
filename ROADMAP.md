# CatgirlGraphEngine roadmap

## Weighted compatibility for scene selection

- **Work ID** CGE-RM-001
- **Status** Active
- **Owner** CatgirlGraphEngine
- **Implementation** [Work items in delivery order](TODO.md#weighted-compatibility-work-items)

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

### 1. Make regions and subregions recognizable in Explorer

Start with the existing Prefabs, Catalog and Outfits clusters. Use the
catalog hierarchy to group descendants. Proximity alone does not imply
membership. Try a subtle tint, a soft outline and a short label for each
visible subgroup. Reveal finer groups as the camera approaches and fade
overlapping labels. Keep the F1 outline toggle available.

Compare the same views from a distance, up close and at an oblique angle.
Check that a user can identify a node's parent region, pick the node and
read its links with outlines hidden. Keep node radii, saved positions,
spacing and collision limits unchanged. Expansion stops at an obstacle
without moving adjacent clusters.

For the follow-up visual study, test whether silhouettes distinguish groups,
properties and selectable values at the same zoom. Compare the existing
palette with an optional family tint. Use the lit parent shapes as the
reference for a separate comparison of screen-space outlines, soft emission
and selective dimming. A selected node must remain easy to identify in a
dense region. The author chose variant I on 2026-12-06. Use G outlines
at rest, dim unrelated vertices on selection and reserve a distinct amber
silhouette for the selected vertex. Comparison labels and callout arrows
belong only to the study images.

### 2. Show incoming and outgoing relations on selection in Explorer

Selecting a node should immediately show separate incoming, outgoing and
undirected groups with counts in the inspector. Show reciprocal directed
links as two distinct relations. Use arrows and text so direction remains
clear without color. Preserve relation types and hide unrelated edges when
a node is selected. Keep local edges legible at close range without
overexposing distant bundles. F2 controls overview edges independently of
selection and the F1 volume toggle.
Selecting a row should isolate its path and identify both real endpoints,
even when an anchor or a folded branch stands in for one of them.

Compare the inspector with the SDK records and manual links on a node with
mixed directions. Verify that folding, zooming and reducing line density
keep every relation accessible. Check that clearing selection restores
the overview. Review both visual stages before calibrating preferences.

#### Sidebar and calibration controls approved for stage 4

Keep the graph visible beside one sidebar with Explore, Inspect and Calibrate
tabs. Preserve selection and camera between tabs. A single persistent keyword
search at the top and Ctrl+F should reach the same global search. Keep the
source fixed while searching for a destination. A selected node should isolate
its direct links independently of the overview visibility toggle.

Use explicit actions such as Add connection, Edit weight and Remove preference.
Show the expected impact before saving when the Engine can calculate it.
Distinguish eligibility and score changes from sampling probabilities, which
depend on the alternative set and temperature. Show a specific reason next to
an unavailable action.

For a new link, offer Add connection and a visual preview. For a linked pair,
offer Set weight or Edit weight with a slider from −1 to +1, a marked zero
and numeric entry. Saving a new connection for later calibration would need
an explicit unreviewed state. Stage 3.5 requires a weight on save. A reviewed
zero participates in the mean and cannot represent a pending review.
The author approved this sidebar for stage 4 on 2026-12-06. Keep the
stage 3.5 requirement for a reviewed weight when saving a new preference.

### 3. Pilot weighted selection in GraphEngine

#### Review one choice with the catalog author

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

#### Implement scoring and search in the DLL

The author approved [quadratic saturation](docs/mirror-selfie-pilot.md#native-pilot-policy)
for the first native pilot. Run it against effective choices in the real
2.5.2 catalog. Report the exact candidate domain for each comparison and
keep the test preferences separate from installed data.

Use the [constraint evaluator](src/Constraints.hpp) to decide feasibility.
Return the total score and a breakdown by contributing rule for valid scenes.
Keep unresolved cases explicit. Offer two distinct operations through the
[public API](include/CatgirlGraphEngine/CatgirlGraphEngine.h).

- **Rank** valid configurations. Use deterministic tie breaking and distinguish
  a proven optimum from the best result found before a limit or cancellation.
- **Sample** valid configurations reproducibly from a seed. Stronger preferences
  should win more often while even the least preferred valid choices remain reachable.

The author approved temperature control for sampling. Low temperature
concentrates draws on preferred combinations. Normal uses the calibrated
distribution. High gives unusual combinations more chances. Chaos ignores
preference weights. All modes preserve locks and hard constraints. Temperature
leaves eligibility, counts and the underlying ranking unchanged.
Use the [approved two-format targets](docs/mirror-selfie-pilot.md#temperature-calibration)
to calibrate the pilot before testing wider choice sets.

Keep existing query and count semantics intact. With preferences disabled,
preserve the legacy result, prompt and random draw sequence. Verify the two
operations against exhaustive enumeration on small independent fixtures.

#### Qualify the SDK and integrate the consumers

1. Package a separate SDK candidate and use CatgirlCLI to replay the pilot,
   inspect explanations and compare seeds, limits and cancellation offline.
2. Have CatgirlGraphExplorer display the effective selections, conflicts and
   score contributions. Distinguish relation type from preference strength.
   Use bounded brightness and screen-space width for strength. Keep semantic
   results accessible even when the overview draws fewer strands.
3. Connect Studio randomization to the same SDK. Preserve locks, NPC identity,
   outfit rules and legacy scenes. Record the seed, temperature, catalog and preference
   revision needed to reproduce a selection. Keep prompt composition in Studio.

### 3.5. Calibrate connections in Explorer

Use the stage 3 SDK to answer a question for one selected node at a time.
Which additional choices can the author connect to it in the current scope?
Keep the existing relations visible alongside a searchable tree of candidate
destinations. Load branches on demand and filter by category, relation type
and direction. Never materialize the full graph of possible pairs.

GraphEngine determines eligibility and explains blocked or unresolved cases.
Explorer distinguishes imported relations, available destinations, authored
overrides and hard conflicts. Preserve direction and actor or scene scope.
Preview a proposed link on the graph, choose its type and initial weight,
then cancel or save through the SDK. Store only reviewed overrides in a
versioned preference set separate from the catalog and visual manual links.
Removing an override restores the underlying relation or its previous absence.

Before stage 4, use the mirror selfie to add one eligible destination beyond
its four defaults. Verify preview, cancellation, duplicate rejection, blocked
choices, persistence and reset. A catalog change must flag missing or stale
endpoints for review. Confirm the source catalog remains byte-identical.

### 4. Edit preferences in Explorer

Stage 3.5 passed author review on 2026-12-06. Reuse its inspector and override storage to
adjust the weights of existing and newly authored connections.

For one eligible pair, show its canonical endpoints,
scope, direction, review state, current preference and any blocking rule.
Keep structural links and hard constraints read-only. Explain why a pair
cannot be edited. Allow an author to preview a change through the SDK,
compare the score breakdown, discard the edit or save a validated revision.
Resetting a preference restores the unreviewed state.

Reopen the saved revision and replay it in the CLI and Studio. Verify that
the same inputs produce the same explanation across all three consumers.
Reject invalid or stale edits without losing the last valid revision.
Confirm that preview and cancel leave saved data untouched. Use the individual
control for inspection, exceptions and corrections.

### Group marker comparison for review

Deferred by the author. This comparison is independent of batch calibration.

In the 004 Explorer, the author found the hexagonal prism visually out of
place next to the smooth spheres. The hierarchy still matters when browsing
before selection. Selection already has an amber highlight and isolated
links. Evaluate the group shape independently of those cues.

1. Capture the current prism as the reference. First try a rounded cube
   (a superellipsoid) with gently curved faces and continuous shading.
   Its slightly squared silhouette should remain visible from an angle.
   Compare it with a sphere with a narrow inset rim if the rounded cube
   still feels out of place. Retain plain spheres for leaves and octahedra
   for properties with children during this comparison.
2. Use identical cameras in dense Prefabs, the mirror selfie, Catalog and
   Outfits. Compare at rest and selected, near and far, head-on and oblique.
   Keep the palette, selection treatment, edges, layout and picking fixed.
3. Ask whether a group is recognizable before clicking and whether it looks
   like part of the same graph at each angle. Check the distinction from
   leaves with F1 off. Show matched crops without callouts. Keep the current
   renderer until the author chooses a treatment.

This is a proposed visual comparison. It does not start batch calibration.

### Iterative batch calibration coordinated in chat

Separate prompt consistency from weight tuning. Resolve hands, attention,
framing and visible garment cues before interpreting a render as preference
evidence. The local Studio replay in `.local/Pilot/v3/TOPOLOGY.md` covers
the single-actor pilot and targeted multi-actor controls. SDK rollout and
matched visual evaluation remain separate steps.

The offline pilot in `.local/Pilot/v4/README.md` compares the v2 and
v4 general tables with the same compositor, domains and seeds. Review
conditional weights against the gesture and framing that survive composition.
Before adoption, resolve conditions per alternative in mixed domains and
test sparse positive evidence for score reversals. Keep the offline
counterfactual separate from native sampling and visual evaluation.

The [catalog-wide plan](docs/catalog-weight-calibration.md) covers all 93
dimensions, including choices outside the pilot. Inventory the context of
each endpoint before judging a pair. A preference may apply generally or
only under explicit conditions. Extend the bounded document contract with
indexed revisions and context resolution before scaling up. Validate the
entire applicable set together in the Engine.

Coordinate repeated batch runs in chat. Each pass generates weights for the
eligible connection set and records confidence. A separate chat evaluates the
results against the same catalog and scope. Feed discrepancies and uncertainty
into the next pass and retain the history of changes between rounds. Keep
structural links and hard exclusions outside the set.

Confidence describes the reliability of a judgment. The signed weight describes
the preference. Track them separately. Per-connection confidence is a suggested
way to locate uncertain judgments. The confidence method, stopping criteria
and adoption of a reviewed revision remain open. Explorer provides individual
adjustments without controls for launching or repeating the batch process.

The first single-character pass used 2,231 experimental weights and the
isolated 0.1.0.5 SDK. Studio reproduced all 1,307 Normal selection changes
across 13,440 trials. Before expanding coverage, review the effect of
uneven positive evidence, test conditional preferences in the scene
that activates them and repeat the blind comparison. Keep the 35 pairs
selected for visible differences separate from frequency estimates.
See `Evidence/GraphEngine/Calibration/Batch/Pass01/` in the workspace.

The second pass runs offline under `.local/Pilot/v2/`. Review the broad
table and the seven-axis study separately. The judge assesses missing
connections using endpoint context and directed paths, records changes
and freezes a candidate for a new reviewer. Record the reviewer's
confidence and unresolved cases alongside the replay. Preserve the
catalog, eligibility rules and earlier pilots throughout the pass.

Independent review of the second freeze reproduced 2,300 general weights
and verified 17 graph walks. In the unchanged 105 domains, 422 of 2,572
eligible pairs still show positive-evidence inversions. The exact mirror
panels preserve the approved contrast. The general table alone does not.
Before expanding action preferences, resolve competing directions in
the Studio prompt. Test the resulting pose, gaze and hand plan together.
See `.local/Pilot/v2/Coordination/PromptAudit/REPORT.md` in the workspace.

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

Use the single-vertex pilot to check the calibration policy. For wider
rollout, reconcile the independently reviewed rounds before adoption.
