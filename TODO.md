# Weighted compatibility work items

The stages are defined in [CGE-RM-001](ROADMAP.md#weighted-compatibility-for-scene-selection).
Work through them in order. Record the result of each review here before
starting the next stage. Product changes belong in the indicated repositories.

### Review on 2026-12-06

| Work item | Delivery | Remaining decision |
| --- | --- | --- |
| [001](#identify-regions-and-subregions) | Completed | The [group marker comparison](ROADMAP.md#group-marker-comparison-for-review) is a separate proposal. |
| [002](#inspect-relations-by-direction) | Implementation and tests complete | Author feedback on mixed directions in Hallway. |
| [003](#calibrate-and-qualify-weighted-selection) | Native pilot and integration complete | Author review before any provisional weight becomes permanent. |
| [003.5](#stage-35-calibrate-connections-in-explorer) | Completed | No test weight adopted. |
| [004](#edit-one-preference-in-explorer) | Completed | SDK 0.1.0.4 remains an isolated candidate. |
| [005](#coordinate-iterative-weight-calibration-in-chat) | Second offline pass reviewed | Resolve prompt conflicts and coverage gaps before broader adoption. |

## Identify regions and subregions

- **Work ID** CGE-TODO-001
- **Parent** [CGE-RM-001](ROADMAP.md#weighted-compatibility-for-scene-selection)
- **Status** Completed
- **Implementation owner** CatgirlsCalibrator

Use Explorer commit `120e2cd` as the visual baseline. Compare the same
camera poses and the same saved cluster placements before and after editing.

- [x] Capture repeatable overview, close and oblique views of the three clusters.
- [x] Map labels and subtle region cues to the existing hierarchy. Check label
      collisions, progressive disclosure and visibility with F1 toggled.
- [x] Compare picking and saved layout against the baseline. At a fixed camera
      position, verify that scaling widens node spacing until contact and that
      further expansion leaves neighboring clusters in place.
- [x] Collect the catalog author's feedback on the shared comparisons before
      adopting the new edge display in the normal build.

Coordination reviewed the matched views and Release results on 2026-12-06.
All nine CTest checks passed. Picking and geometry matched both catalogs.
At fixed camera and FOV on 2.5.2, the Outfits-to-Props distance increased
from 70.88 to 82.38 px. Contact with Catalog stopped further growth at
0.01 units of clearance without moving neighbors. The Explorer worktree
holds the local evidence in `.local/visual/cge-todo-001/review/verification.json`
and the adjacent comparison sheets. Visible window placement remains untested.

The author found it difficult to distinguish parents from children and to
follow faint local edges at close range. Keep edge styling fixed in the
following experiment so changes in node appearance can be judged separately.

- [x] Compare the current spheres with hexagonal prisms for groups,
      octahedra for properties and spheres for selectable values on 2.5.2.
      Use the same camera, graph, layout and lighting for each capture.
- [x] Repeat the shape comparison with a subtle parent-derived tint in a
      separate test variant. Check small descendants and dense neighborhoods
      for lost contrast. Leave the default palette and saved state intact.
- [x] Compare a hierarchy-based shape assignment with and without soft
      face and rim lighting on nonterminal nodes. Keep leaves unchanged
      between the two views. Prioritize Prefabs and dense Catalog families.

The isolated 2.5.2 study on 2026-12-06 reproduced the stock overview and
Prefabs focus pixel for pixel. Variant F made parent faces easier to identify
than the subtle family tint in the close views. All 486 sampled leaf pixels
matched E across three views. Dense links still obscured parts of Catalog.
See `.local/visual/node-shape-study/README.md` in the Explorer worktree.
The first study kept the product renderer unchanged for visual review.

- [x] Compare the lit baseline F with group outlines G and soft emission H
      in the same Prefabs and Catalog views. Check silhouette visibility
      under partial occlusion and keep the edge pass unchanged.
- [x] Compare selection with contextual dimming I against F, G and H.
      Inspect group and leaf selection, preserved neighbors and ancestors,
      and the cost of the rendering changes where measurable.

The 2026-12-06 follow-up reproduced all three prior F frames. Depth and
inspector pixels matched across variants in eight views. G separated parent
silhouettes at rest. I retained the selected node and its neighborhood while
dimming unrelated nodes. The native amber cue remained hard to locate among
109 retained vertices in dense Prefabs and on a partly occluded Catalog leaf.
The added median GPU draw time ranged from 0.07 to 0.19 ms on the test GPU.
See `.local/visual/node-shape-study/outline-study/README.md` in the Explorer
worktree. The author selected I on 2026-12-06.

- [x] Integrate the study's G outlines at rest and I on selection. Make the
      selected node distinct from its neighbors on the visible silhouette.
      Check a group with many children and a partly occluded leaf without
      study annotations. Preserve picking, hierarchy, layout and camera.

On 2026-12-06 the Explorer Release build passed 10/10 CTest checks.
The selected marker has an amber face and gold silhouette. Direct neighbors
and ancestors retain their brightness. Unrelated markers render at 45%.
The dense Prefabs group, partly occluded Catalog leaf and orange Outfits
group were reviewed in the actual renderer. Clearing selection restored
the resting marker colors exactly. Picking retains its spherical hit area.
See `.local/visual/node-shape-study/product-node-selection/README.md`
in the Explorer worktree for the paired captures and measurements.

## Inspect relations by direction

- **Work ID** CGE-TODO-002
- **Parent** [CGE-RM-001](ROADMAP.md#weighted-compatibility-for-scene-selection)
- **Status** Active
- **Implementation owner** CatgirlsCalibrator

Use an isolated build so the reviewed CGE-TODO-001 executable stays available.

- [x] Extend the current inspector with incoming, outgoing and undirected
      lists. Include counts, relation type, endpoint and provenance.
- [x] Link row selection to path highlighting and keep direction readable
      with arrows and text. Restore the prior view on deselection.
- [x] Check reciprocal links, manual links, folded branches and anchored
      bundles against the underlying records at near and far camera positions.
- [x] Review the selfie pilot with the catalog author. The author approved
      the additional landscape connection exercise in 003.5.
- [ ] Collect the author's feedback on a mixed-direction node. Use Hallway
      in `Evidence/GraphEngine/Calibration/EditPreference/Sidebar/review/03-inspect-hallway.png`.
- [x] Increase close-range local edge visibility. Keep distant bundles legible,
      isolate direct connections on selection and restore the previous F2
      overview state on deselection. Verify actual endpoints, folded branches,
      manual links, both catalogs and the 003.5 connection preview.

On 2026-12-06 the standard and 003.5 Explorer builds each passed 10/10
CTest checks. Selecting a node shows its direct structural links and the
incident relations allowed by filters. Small families have brighter strokes.
Selecting an inspector row isolates its path. Clearing selection restores
the F2 overview setting in both catalogs. Seven isolated bundle captures
matched the previous renderer exactly. The connection preview passed in
the 003.5 build. See `.local/visual/product-line-selection/README.md` in
the Explorer worktree for the matched views and the verification report.

Coordination reviewed the isolated 2.5.2 inspector on 2026-12-06. Hallway
showed two incoming, one outgoing and five undirected relations. The selfie
showed four outgoing defaults. A separate manual overlay exercised reciprocal
links because the imported graph has no reciprocal pairs. All nine CTest
checks passed. Clearing the selection restored the same frame. See the
Explorer worktree's `.local/visual/cge-todo-002/verification.json` and
`relation-review/` captures. The 004 sidebar replay also exercised Hallway.
The remaining review concerns how the author reads its three direction groups.

## Calibrate and qualify weighted selection

- **Work ID** CGE-TODO-003
- **Parent** [CGE-RM-001](ROADMAP.md#weighted-compatibility-for-scene-selection)
- **Implementation owner** CatgirlEngine
- **Status** Active

The [mirror selfie review table](docs/mirror-selfie-pilot.md) is ready.
The 2.5.2 pilot covered 21 evaluations, 16 queries and seven Studio
projections. The coordinator replayed the landscape case and the separate
occupied-hands control. The evaluator does not allocate a hand to the phone
in the selfie pose. The author prefers portrait over landscape and considers
reading during the selfie possible but very unlikely. The author approved
the [quadratic policy](docs/mirror-selfie-pilot.md#native-pilot-policy)
for the first native pilot. Fixture weights are provisional.

- [x] Prepare a review table for `mirror-selfie-full` with canonical IDs,
      effective scope, rationale and expected outcomes. Include a hard conflict,
      an unreviewed pair and an unusual valid pair.
- [x] Agree on temperature control for sampling, including a Chaos mode
      that ignores preferences while preserving hard constraints and locks.
- [x] Agree on the [two-format pilot](docs/mirror-selfie-pilot.md#temperature-calibration)
      targets. Portrait shares are 98% at low temperature, 85% at normal,
      65% at high and 50% in Chaos.
- [x] Test the proposed sampling curve independently of the production DLL.
      The [simulation](docs/mirror-selfie-pilot.md#offline-simulation) reproduced
      the target frequencies within 0.10 percentage points in all four modes.
- [x] Compare sums, flat means and hierarchical means in a separate simulation.
      Measure how much a single negative preference changes the score and draw
      probability as paths, choice counts and dimension counts grow. Check
      uneven groups, repeated edges, multiple penalties and a mitigation.
      The [stress test](docs/mirror-selfie-pilot.md#aggregation-stress-test)
      found dilution in large groups and masking under a fixed penalty floor.
- [x] Test hierarchical positive scores with progressively saturating negative
      penalties. Measure the effect of additional negatives after a −1,
      repeated weak negatives, unequal groups and long sequences. Compare
      the results with the original mean and the fixed penalty floor.
      The [cumulative experiment](docs/mirror-selfie-pilot.md#cumulative-penalty-experiment)
      preserved the second penalty. Squaring the remaining magnitudes reduced
      the bias against long sequences of weak negatives.
- [x] Approve hierarchical positive affinity, quadratic saturation and
      calibrated sampling for the native pilot.
- [ ] Review provisional pair weights with the author before making them
      persistent catalog preferences.
- [x] Implement versioned preferences, explanations, ranking and seeded
      sampling in the DLL. Compare small cases with exhaustive enumeration.
- [x] Replay fixed seeds across temperatures. Check the observed split,
      unchanged eligibility and locks, and independence from weights in Chaos.
      The [native pilot](docs/mirror-selfie-pilot.md#native-pilot-results)
      passed for explicit alternatives. The original 0.1.0.1 SDK is preserved.
- [x] Package the weighted operations as SDK 0.1.0.2 on ABI 1 and verify
      the runtime identity, existing exports and native pilot.
      On 2026-12-06, the installed package retained all 18 exports and passed
      six CTest groups. Two rankings, 262,144 seeded draws and 14 legacy
      responses matched the references byte for byte. See the workspace
      evidence in `Evidence/GraphEngine/Calibration/Integration/SDK/parity.json`.
- [x] Exercise weighted ranking and sampling through CatgirlsCLI and replay
      the historical command contracts.
      Release x64 passed 58 weighted cases and both legacy suites (108 and
      112 cases). The pilot produced 32,082, 27,789, 21,237 and 16,294
      portrait draws out of 32,768 seeds in Low, Normal, High and Chaos.
      See `Evidence/GraphEngine/Calibration/Integration/CLI/weighted-replay.json`.
- [x] Inspect effective selections, conflicts and score contributions in
      CatgirlsCalibrator. Check visibility, folds and anchor routing.
      Coordination reviewed the portrait route and the seated-camera conflict
      in `Evidence/GraphEngine/Calibration/Integration/Explorer/weighted-review.png`.
      The folded view retained the canonical destination and both anchors.
- [x] Exercise opt-in weighted scene selection and reproducible prompts in
      CatgirlsStudio. Check locks, legacy behavior and both publication modes.
      Both offline publications passed the scene and tamper checks. A seeded
      Chaos roll selected landscape with reading and produced a 1536 by 1024
      request. No image was generated. See the workspace evidence in
      `Evidence/GraphEngine/Calibration/Integration/Studio/README.md`.
- [x] Reconcile the three loaded modules and results against the same pilot.
      Run the [rollout checks](ROADMAP.md#acceptance-before-wider-rollout)
      for feasibility, locks, reproducibility, legacy parity and timing.

The 2026-12-06 integration passed 38/38 checks after three runtime rechecks
with the same binaries. The first run recorded 32/35. Explorer required
the normal process heap for tracing. Studio and CatalogCheck required shorter
test paths after loader failures at 253 and 252 characters. The Studio probe
recorded IL3000 because embedded WPF assemblies return an empty location.
All three consumers loaded SDK 0.1.0.2 ABI 1 and reproduced the same 131,072
format choices and ranking for `native-mirror-selfie-experiment-1`. See
`Evidence/GraphEngine/Calibration/Integration/Qualification/runs/20261206T120125.409598Z/RESULTS.md`.
The integration is qualified for stage 3.5. Production weights remain subject
to author review.

## Stage 3.5. Calibrate connections in Explorer

- **Work ID** CGE-TODO-003.5
- **Parent** [CGE-RM-001](ROADMAP.md#weighted-compatibility-for-scene-selection)
- **Status** Completed
- **Implementation owner** CatgirlsCalibrator
- **Depends on** [CGE-TODO-003](#calibrate-and-qualify-weighted-selection)

- [x] Have CatgirlEngine expose candidate destinations for one selected node,
      with scope, direction, eligible relation types and reasons for rejection
      or uncertainty. Keep hard conflicts and structural links read-only.
      [Operation 13](docs/calibrated-connections.md) in the isolated 0.1.0.3
      candidate returned 686 outgoing destinations in 55 groups for the selfie.
      A one-row page evaluated one destination. All seven native test groups
      passed. Ranking and sampling retained byte parity with 0.1.0.2.
- [x] Add a searchable, lazily loaded hierarchy beside the existing relations.
      Distinguish available, imported, overridden and blocked entries. Check
      that browsing never constructs or draws every possible pair.
- [x] Preview a temporary edge, choose its type, direction and initial weight,
      then cancel, save or remove the override through the SDK. Keep catalog
      data and manual display links unchanged.
- [x] Test duplicates, conflicts, reload, stale IDs and reset to the original
      four defaults.
- [x] Review one new selfie connection with the author before starting
      CGE-TODO-004.

The author approved the selfie-to-landscape exercise and the transition
to 004 on 2026-12-06. The test weight of −0.25 remains disposable.

On 2026-12-06, coordination reviewed the isolated Explorer candidate and
replayed operation 13. The only authorable type is a directed preference.
Landscape 3:2 was the fifth destination in the disposable exercise. The
score went from 0 to −0.25 and returned to 0 after removal. All four catalog
defaults remained intact. The reviewed preview and persistence sequence is
in `Evidence/GraphEngine/Calibration/Connections/Explorer/preference-lifecycle.png`.
The candidate and default Explorer each passed 10/10 tests. The default SDK
remains 0.1.0.2. No production preference was saved.

## Edit one preference in Explorer

- **Work ID** CGE-TODO-004
- **Parent** [CGE-RM-001](ROADMAP.md#weighted-compatibility-for-scene-selection)
- **Status** Completed
- **Implementation owner** CatgirlsCalibrator
- **Depends on** [CGE-TODO-003.5](#stage-35-calibrate-connections-in-explorer)

- [x] Extend the Engine contract to preview and update a saved weight in
      one revision. Preserve duplicate checks on creation and keep reviewed
      zero distinct from removal. Qualify a separate candidate SDK.
- [x] Implement Explore, Inspect and Calibrate in one sidebar. Share global
      keyword search with Ctrl+F, keep the camera and selection across tabs,
      and keep the source fixed while searching for another endpoint.
- [x] Provide explicit connection and preference actions, a signed slider
      with a zero mark, numeric input and a way back without losing context.
- [x] Show eligibility and the reason for read-only relations. Keep display
      intensity separate from the preference returned by the SDK.
- [x] Preview a single change and its score breakdown. Support cancel, save
      and reset to unreviewed through the Engine contract.
- [x] Check that cancel, invalid input and stale revisions preserve saved data.
      Reopen the saved revision and compare explanations across all consumers.
- [x] Review the single-pair controls for inspecting and correcting exceptions.

On 2026-12-06 the isolated SDK 0.1.0.4 passed 8/8 native tests. Its
operation 13 updates an existing directed preference in one revision.
The CLI and Studio reopened byte-identical fixture documents for update,
reviewed zero and reset. Their complete rankings and breakdowns matched.
The sidebar passed 10/10 tests on 0.1.0.3. Coordination reviewed Prefabs,
Hallway with collapsed source details and the fixed selfie source.
See `Evidence/GraphEngine/Calibration/EditPreference/` for separate Engine,
CLI, Studio and Sidebar reports. The installed default remains 0.1.0.2.

The 0.1.0.4 Explorer passed 10/10 tests. Coordination reviewed the
captured editor, reviewed zero and blocked camera in the hidden product
window. The slider reached both endpoints and zero. Cancel, invalid input
and stale writes preserved the last valid file. The independent replay
passed 5/5 checks using the documents written by Explorer. Engine, CLI
and Studio CatalogCheck matched the complete Explorer ranking for +0.50,
reviewed zero and removal. The last two scored zero with one and no
contributions respectively. The review used disposable data only.
See `Evidence/GraphEngine/Calibration/EditPreference/Qualification/runs/261206T151932216414Z/report.json`.

## Simulate a scene draw in Calibrator

- **Work ID** CGE-TODO-004.1
- **Parent** [CGE-RM-001](ROADMAP.md#weighted-compatibility-for-scene-selection)
- **Status** Completed
- **Implementation owner** CatgirlsCalibrator
- **Depends on** [CGE-TODO-004](#edit-one-preference-in-explorer)

- [x] Run the installed CatgirlEngine sampler on the active scene and saved
      preferences with an explicit domain, seed and temperature.
- [x] Inspect alternative scores and probabilities, scoped connection weights,
      and verified pair restrictions. Support clearing and replaying a draw.
- [x] Validate the Release x64 debugger command and preserve local captures
      and regression results.

Checkpoint on 2026-12-07. `feat/calibrator-draw-inspector` is checked out at
`bde6bd3` with the existing source reorganization. VAW revision 3 resolved the
Calibrator binding. Use the installed CatgirlEngine 0.2.0.0 and the existing
`CalibrationScene.json` debugger entry point. The weighted ABI reports scoped
contributions for eligible alternatives and reasons on blocked alternatives.
Any pair-specific block needs separate evidence from the connection operation.

Local qualification on 2026-12-07 passed all ten Release x64 tests and the
existing weighted-pilot and connection-edit smokes. The hidden draw smoke
matched the direct Engine result and verified repeatability, preference-file
integrity, six pair blocks with a portrait lock, a domain with every
alternative blocked, and the disabled button without a scene. The regular
launcher used the resolved F5 command and working directory at `-1800,200`.
[Qualification reports and captures](../Evidence/GraphEngine/Calibration/DrawInspector/README.md)

## Coordinate iterative weight calibration in chat

- **Work ID** CGE-TODO-005
- **Parent** [CGE-RM-001](ROADMAP.md#weighted-compatibility-for-scene-selection)
- **Status** Active

Follow the [catalog-wide plan](docs/catalog-weight-calibration.md).
The group marker comparison is deferred. The author authorized a first
experimental pass, randomized CLI trials and 70 single-character API images.
Use an isolated revision without changing production defaults.

- [x] Reconcile two blind assessments of 14,903 directed keys covering
      all 105 prefabs against format, camera, gaze, primary action and
      background, plus supported imported pairs. Retain context and abstentions.
      Pass01 accepted 1,588 positive, 384 negative and 259 explicit neutral
      weights. It kept 9,412 context-dependent cases, 3,051 unresolved cases
      and 209 hard exclusions out of the global table. See the workspace
      `Evidence/GraphEngine/Calibration/Batch/Pass01/Reconciled/verification.json`.
- [x] Compare neutral and weighted selection on matched unfiltered trials.
      Keep the 35 changed pairs for visual review separate from estimates.
      In 13,440 paired draws per mode, selections changed 2,812 times on
      Low, 1,307 on Normal, 446 on High and never on Chaos. In Studio,
      1,188 Normal changes affected content and 119 affected only format
      or size. See `Pass01/Studio/PromptImpact/results.json`.
- [ ] Check the positive mean against sparse coverage before adoption.
      In 193 Normal switches the selected alternative scored higher
      with only a strict subset of the positive evidence and unchanged
      remaining evidence. See `Pass01/affinity-audit.json`. Test any
      alternative aggregation against length bias and the author anchors.
      In the v4 offline replay, 48 of 113 new positive general weights
      decreased the score in their witness scene and two tied. The same
      issue affected 101 of 123 positive conditional challenges. Keep
      both sets as regression cases before changing the formula.
- [x] Generate and inspect 70 distinct single-character images. Compare
      Studio prompts and provider inputs with the chosen scenes. Preserve
      image sidecars and report ambiguous or unsuccessful results.
      All 70 prompts and payloads replayed exactly. The PNGs had distinct
      pixels and matched their requested sizes. Masked review preferred
      20 weighted scenes and 12 neutral scenes with three ties. All had
      one protagonist. The sample deliberately selected different prompts.
      See `Pass01/gallery.html`, `Pass01/review-summary.json` and the
      `.local/Pilot/v0/` batch. One HTTP 500 was retried successfully.
- [x] Run the v1 pilot in `.local/Pilot/v1/` with the archived A09 reference.
      Hold studio-arch, portrait size, identity, slender build, small bust
      and outfit fixed. Use one reference and six matched Low draws with
      and without experimental weights on each of seven axes. Verify that
      each pair changes exactly one prompt field. Keep these local weights
      separate from catalog-wide recalibration.
      Verified 91 distinct PNGs in 91 attempts at 1024 × 1536 and reviewed
      all 42 pairs in `.local/Pilot/gallery.html`. Camera crop requests
      often yielded full-body views. Side gaze could also rotate the torso.
      The candidate used 73 local context weights and no production edits.
- [x] Review the first weights independently, then have a separate judge
      correct the candidate and assess missing connections, including
      longer routes. Have another reviewer inspect the frozen revision
      and report confidence. Keep this pass offline in `.local/Pilot/v2/`.
      The corrected freeze has 2,300 general rows, 17 guarded variants and
      73 Iris ratings. It passed independent replay with 8/10 confidence
      for controlled experiments and 5/10 for aesthetic generalization.
      See `.local/Pilot/v2/FinalReview/REPORT.md`. The mirror contrast
      requires its specific panel. The general ledger alone reverses it.
- [x] Trace the offline Studio prompt path and audit conflicts between the
      scene, pose, action and appearance in the existing single-actor domains.
      All 161 archived payload prompts matched. Separate stress cases
      identified 26 action conflicts across 13 poses. See the workspace
      `.local/Pilot/v2/Coordination/PromptAudit/REPORT.md`.
- [x] Resolve simultaneous hand use, gaze and pose text. Preserve locks,
      validate crop and garment references and repeat the prompt audit.
      Keep the rare phone-and-book scene feasible with compatible staging.
      The isolated Engine and Studio replay covered all 26 flagged cases,
      1,739 existing inputs and 310 garment and camera combinations.
      See `.local/Pilot/v3/TOPOLOGY.md` and `Replay/verification.json` there.
- [ ] Qualify the compositor changes for a new SDK identity before adoption.
      Compare archived prompts separately from saved draft stability.
- [x] Run the next offline calibration in `.local/Pilot/v4/`. Review the
      v2 freeze against the corrected compositor, rate uncovered connections
      and inspect longer routes in context. Challenge the new freeze
      independently and compare matched selection and prompt changes.
      The local candidate has 2,394 general weights after 123 additions
      and 29 transfers into conditional rules. Of 450 challenges, 170
      received scoped ratings. Replay covered 105 matched scenarios and
      840 single-axis panels. See `.local/Pilot/v4/README.md`.
- [x] Verify an opt-in Studio workbench checkpoint with the 2,394 general
      v4 ratings. Exercise enabled and disabled rolls with locks and compare
      native choice scores. Keep the scoped research rules and explicit
      scene requests separate. See Studio `docs/weighted-scenes.md`.
- [ ] Resolve guards per effective alternative before shipping mixed
      domains. Test walking, interrupted gestures and locked mirror crops.
      Compare the probability of distinct rendered outcomes when several
      camera labels resolve to the same prompt. Keep the general-only
      baseline separate from scoped runs.
- [ ] Repeat a matched-size comparison with tighter framing checks for
      ears, selfie point of view, gaze and adult visual identity.

- [ ] 005.1 Freeze the catalog, enumerate all dimensions and disambiguate
      shared values by axis. Record endpoint context, exclusions, dormant
      choices, unresolved cases and unsupported domains.
- [ ] 005.2 Define and test optional conditions on both endpoints and the
      pair. Resolve one weight per effective instance with an explanation.
- [x] 005.3a Increase the bounded document limit from 128 to 1,024 preferences
      as an interim step. Verify the boundary, editing, consumer replay,
      throughput and preservation of the 004 candidate.
      The 0.1.0.5 candidate passed 9/9 Engine and 13/13 integration checks.
      All three consumers accepted 1,024 and rejected 1,025. Editing at the
      limit preserved the other 1,023 weights. On the two-alternative control
      the median ranking call rose from 3.58 to 11.36 ms. See the workspace
      `Evidence/GraphEngine/Calibration/Capacity1024/Engine/capacity.json` and
      `Capacity1024/Qualification/runs/261206T161814526688Z/report.json`.
- [ ] 005.3b Qualify a versioned, indexed store without a pilot-sized global cap.
      Preserve the v1 replay. Test the full active set and atomic edits.
- [ ] 005.4 Run a stratified calibration round against author anchors.
      Compare independent judgments, confidence and scene-level effects.
- [ ] 005.5 Expand by domain, including wardrobe, interactions and shared
      lists. Record the coverage of each scope and every remaining gap.
- [ ] 005.6 Repeat independent review and adjudication until convergence
      or explicit deferral. Preserve human decisions and round history.
- [ ] 005.7 Reconcile all consumers on the same revision. Review the
      distribution, costs and outstanding cases before author approval.
      Keep adoption and rollback separate from generation.
