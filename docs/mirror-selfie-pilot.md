# Mirror selfie compatibility pilot

This is the author review packet for [CGE-TODO-003](../TODO.md#calibrate-and-qualify-weighted-selection). The review changes one choice at a time on a fixed one-actor draft. Numeric weights are still open.

## Catalog and current defaults

The active 2.5.2 source entry is `/prefabs/104` in `Worktrees/CatgirlStudio/expansion25/data/prefabs.json`. Its label is “Selfie de corpo inteiro no espelho” and its category is “Em pé”. The installed SDK graph identifies it as `prefabs#/k:prefabs/id:mirror-selfie-full`, with source ID `mirror-selfie-full`. All four source files in the Studio and Explorer 2.5.2 worktrees match the installed catalog manifest.

| Default field | Effective owner | Canonical target |
| --- | --- | --- |
| Camera | Scene | `catalog#/k:vars/k:camera/k:options/id:full` |
| Background | Scene | `catalog#/k:vars/k:background/k:options/id:exp2-dressing-mirror` |
| Gaze | Actor | `catalog#/k:vars/k:gaze/k:options/id:exp2-downward-soft` |
| Format | Scene | `catalog#/k:vars/k:format/k:options/id:portrait` |

All four edges point from the prefab to the listed target. Each edge has type `prefab-default`, its field as qualifier, and `source-owner` provenance pointing to the prefab's `defaults` member for that field. The installed SDK reports their relation role as `Default`. The imported edge value `1.0` carries no author preference.

The installed SDK's existing `applyPrefab` operation applied the pose and gaze for actor `a` and the camera, background and format for the scene in separate calls. The CLI then reported all five choices effective. Repeating the scene call with `attributes.format` locked to `landscape` preserved it. A query over `portrait` and `landscape` returned only the locked landscape witness.

## Eligibility in the fixed draft

The draft has one active actor, a neutral expression, no actions or interactions, no explicit targets and the four defaults. The camera uses the default participant target. Each query varied one field with the other inputs fixed.

| Owner and field | Eligible / declared | Observed boundary |
| --- | ---: | --- |
| Scene `attributes.camera` | 12 / 14 | `exp2-seated-editorial` fails `camera-needs-seated-poses`. `exp2-pool-eye-level` fails `pool-background-required`. |
| Scene `attributes.background` | 92 / 92 | Includes `bedroom`. Its catalog text supplies no mirror while the literal pose still describes one. |
| Actor `attributes.gaze` | 16 / 16 | Includes `viewer`. Changing the expression to `happy` suppresses the selected downward gaze with `pose-or-expression-controls-eye-closure`. |
| Scene `attributes.format` | 7 / 7 | Includes `landscape` and `square`. |

The close-up camera `portrait` is effective in the fixed draft even though its head-and-shoulders text competes with the head-to-toe pose. Setting `composition=mascot` makes that same camera inapplicable under `camera-crops-mascot-target`. The composition choice is a separate axis from the image format.

These counts cover owner-local, single-field eligibility under the declared rules. The CLI rejects querying `pose.prefabId` and rejects a joint query over scene format and actor gaze. The Studio projection also reports full-scene satisfiability as unknown.

## Pose, hand use and props

- **Pose.** The literal at `prefabs#/k:prefabs/id:mirror-selfie-full/k:pose` describes a standing, head-to-toe reflection. One hand holds an upright smartphone at chest height, the other arm rests at the actor's side, and the actor looks at the screen. Setting `idlePose=neutral` and `mascotPose=laptop` left the SDK-projected pose text identical, even though the CLI marked both stored fields effective. The pilot uses the literal prefab pose when assessing pose variants.
- **Phone and handheld props.** The smartphone is represented in the pose text. The four prefab edges contain no hand or prop binding. The prefab is absent from `occupiedHandPoses`, which supplies no per-hand allocation for the phone. The evaluator leaves `streamProp=controller` effective with `theme=streamer`, despite the catalog text describing a controller held in the hands. It suppresses `streamProp=rgb` with `stream-prop-needs-declared-setup` in that context. The scene-level parasol is suppressed with `non-coastal-background` in the dressing room.
- **Declared actions on the selfie.** `read` and `photograph` both remain effective. They redirect attention to the book or handheld camera and suppress the selected gaze with `directed-attention-replaces-gaze`. `photograph` has its own handheld camera text and resource claim. The checks supply no physical compatibility verdict for combining either action with the literal phone pose.
- **Separate book control.** Change only the pose to `brucos` on the `read` draft and keep the neutral expression and unlocked gaze. The pose text uses both hands to support the chin, and `occupiedHandPoses` expressly lists `prefabId:brucos`. The evaluator suppresses `read` with `activity-hands-occupied-by-pose` and an action-only query for `read` returns exact `UNSAT`. With `idle` and unlocked `idlePose=neutral`, the same query returns exact `SAT`. Locking that idle pose makes the book action inapplicable again under the same rule.

## Pair review table

The first endpoint is `prefabs#/k:prefabs/id:mirror-selfie-full` throughout the table, except in the separate book control. “Open” means an author decision is pending. “Unreviewed” preserves the neutral case required by the roadmap. Rule and coverage checks have no weight.

| Canonical second endpoint | Scope | Rationale | Expected outcome for review | Weight |
| --- | --- | --- | --- | --- |
| `catalog#/k:vars/k:camera/k:options/id:full` | Actor + scene | Shows the full reflection. The camera default also describes eye-level framing, while the pose puts the phone at chest height. | Effective default. Review how much the full-body framing should matter. | Open |
| `catalog#/k:vars/k:background/k:options/id:exp2-dressing-mirror` | Actor + scene | The room explicitly supplies a full-length mirror. | Effective default. Review how much the explicit mirror should matter. | Open |
| `catalog#/k:vars/k:gaze/k:options/id:exp2-downward-soft` | Same actor | Fits looking down at the phone screen. The gaze can become inapplicable. | Effective default with the neutral expression. Review only effective gaze. | Open |
| `catalog#/k:vars/k:format/k:options/id:portrait` | Actor + scene | A vertical 2:3 canvas fits a standing full-length reflection. | Prefer portrait over landscape with the other defaults fixed. | Open |
| `catalog#/k:vars/k:format/k:options/id:landscape` | Actor + scene | A wider canvas can still show the entire reflection. The SDK projection retains both 1536×1024 and full-body framing. | Sample less often than portrait while keeping this choice reachable. | Open |
| `scene25#/k:actions/id:read` | Same actor with the mirror selfie | The author considers reading during a selfie physically possible but very unlikely. | Keep rare when the actor can hold both objects. Check hand availability and effective attention separately. | Open |
| `catalog#/k:vars/k:format/k:options/id:square` | Actor + scene | The solver accepts 1:1. This packet leaves its aesthetic fit unevaluated. | Eligible with the roadmap's unreviewed neutral treatment. | Unreviewed |
| `catalog#/k:vars/k:camera/k:options/id:fullabove` | Actor + scene | Keeps head-to-toe framing. The higher viewpoint changes the relation to the phone in the pose. | Effective. Ask whether that camera direction suits the selfie. | Open |
| `catalog#/k:vars/k:camera/k:options/id:portrait` | Actor + scene | The close-up competes with the literal full-length framing. Mascot composition has its own crop guard. | Effective in the fixed draft. Inapplicable with mascot composition. | Open in the fixed draft |
| `catalog#/k:vars/k:background/k:options/id:bedroom` | Actor + scene | The room description does not specify a mirror. The pose still supplies one. | Effective. Ask whether a mirror should also appear in the background choice. | Open |
| `catalog#/k:vars/k:gaze/k:options/id:viewer` | Same actor | Viewer-facing gaze competes with the pose's screen-directed gaze. | Effective with the neutral expression. Ask whether it suits the selfie. | Open |
| `catalog#/k:vars/k:camera/k:options/id:exp2-seated-editorial` | Actor + scene | The framing requires a seated participant. | Inapplicable for the standing selfie. The restricted query returns exact `UNSAT`. | — |
| `catalog#/k:vars/k:streamProp/k:options/id:controller` | Same actor, streamer theme | The hands appear only in the pose and prop text for this pairing. | Effective in the evaluator. Physical fit awaits a hand-use decision. | — |
| `scene25#/k:actions/id:read` | Same actor, separate control with `prefabs#/k:prefabs/id:brucos` | The action requires hands and the pose occupies them. | Suppressed by `activity-hands-occupied-by-pose`. The restricted query returns exact `UNSAT`. | — |

## Author review

On 2026-12-06 the author preferred portrait 2:3 over landscape 3:2 and classified reading during a mirror selfie as very unlikely but possible. The separate two-hands-occupied control remains a hard conflict.

The pilot scale runs from −1 to +1. Negative values discourage eligible pairs, zero is neutral and positive values favor them. Even −1 preserves a chance of selection. Keep an explicit neutral review distinguishable from an unreviewed pair.

## Temperature calibration

The author approved the following target probabilities on 2026-12-06.
Hold the actor, pose, gaze, background and camera fixed. Restrict the
unlocked format to portrait 2:3 and landscape 3:2.

| Mode | Portrait 2:3 | Landscape 3:2 |
| --- | ---: | ---: |
| Low | 98% | 2% |
| Normal | 85% | 15% |
| High | 65% | 35% |
| Chaos | 50% | 50% |

These probabilities describe repeated sampling, with no quota per batch.
They constrain relative odds for this pair only. They do not determine
absolute weights or predict the split across all seven formats. Chaos
ignores preferences. Every mode must honor locks and hard exclusions.
With format locked to an eligible option, every draw must keep that format.

### Offline simulation

The two-format experiment used a unit score difference and a softmax curve.
For a target portrait probability `p`, the temperature was `1 / ln(p / (1 - p))`.
Chaos drew uniformly among eligible formats. Each mode used 200,000 draws
with seed `20261206`.

| Mode | Temperature at unit difference | Observed portrait share |
| --- | ---: | ---: |
| Low | 0.256949 | 98.0110% |
| Normal | 0.576501 | 84.9010% |
| High | 1.615407 | 65.0170% |
| Chaos | Uniform | 50.0845% |

An independent replay matched the saved results, including 34 controls for
repeatability, locks, exclusions and score changes. Run `python -B
Evidence/GraphEngine/Calibration/MirrorSelfie/simulate.py` from the workspace
root to reproduce the experiment. Eligibility was simulated. The production
DLL, multi-rule aggregation and the full format domain remain untested here.

### Aggregation stress test

The synthetic comparison changed one reviewed edge from 0 to −1 between
otherwise identical eligible candidates. It averaged unique effective edges
per choice, choices per dimension, then dimensions per candidate. The test
excluded unreviewed edges and counted explicit zeros. With equal group sizes,
the penalty retained its original magnitude divided by the number of scored
edges. The following shares refer to the penalized candidate at normal
temperature, with 200,000 draws per comparison.

| Equally weighted edges | Penalty retained | Expected share | Observed share |
| ---: | ---: | ---: | ---: |
| 1 | 100% | 15.00% | 15.0990% |
| 10 | 10% | 45.67% | 45.6070% |
| 100 | 1% | 49.57% | 49.4915% |
| 1,000 | 0.1% | 49.96% | 49.8695% |

With 100 edges split into groups of 1 and 99 across two dimensions, the
singleton retained 50% of its penalty. Each edge in the larger group retained
about 0.505%. The hierarchy removed the sum's advantage for longer sequences
of identical positive weights but made the location of a negative decisive.

The experimental floor charged at least half the largest negative magnitude.
It retained a 0.5 penalty in the balanced 1,000-edge case. In a ten-edge
choice with a −1 already present, changing a second edge from 0 to −0.9
had no additional effect under that floor. Neither policy has been adopted.

Run `python -B Evidence/GraphEngine/Calibration/HierarchicalMean/simulate.py`
from the workspace root. The adjacent README and results.json document
the 26 marginal cases, 14 additional comparisons, nine eligibility controls
and the original temperature check. The replay matched the saved report.
These artificial pairs do not measure how often such cases occur in the catalog.

### Cumulative penalty experiment

The experiment kept the original hierarchy for the positive part of every
effective, reviewed weight, including zeros. It subtracted the largest
negative magnitude `m` in full. For the remaining distinct penalties it
compared the sum of magnitudes with the sum of squared magnitudes. Calling
that sum `r`, the extra penalty was `(2 - m) * r / (2 - m + r)`. The
experimental ceiling of 2 applies to the total penalty. Individual edge
weights still range from −1 to +1. A ceiling of 1 left no room after a −1.

Each row shows the observed share of the penalized option against a matching
control with those weights set to zero. Both options were eligible. Each
normal-temperature comparison used 200,000 draws with seed 20261206.

| Negative weights | Sum of remaining magnitudes | Sum of remaining squares |
| --- | ---: | ---: |
| One −1 | 15.10% | 15.10% |
| One −1 and one −0.9 | 7.25% | 7.55% |
| Three −1 | 5.26% | 5.26% |
| Ten −1 | 3.58% | 3.58% |
| One thousand −1 | 3.05% | 3.05% |
| One thousand −0.01 | 5.23% | 45.40% |

The two variants retained the full effect of one −1 among 99 positives.
The squared variant still penalizes longer sequences of distinct negatives
and favors splitting one −1 into two −0.5 edges. Both variants approach
the ceiling, so each additional penalty eventually has very little impact.
These results describe synthetic pairs. The author selected the squared
variant for the native pilot.

Run `python -B Evidence/GraphEngine/Calibration/CumulativePenalty/simulate.py`
from the workspace root. The adjacent results.json and README document the
simulation, including hard exclusions, locks and Chaos. The coordinator
reproduced the report byte for byte and checked the normal-temperature
probabilities independently for the repeated-weight series.

## Native pilot policy

For each eligible candidate, count each reviewed, effective preference once
in its scope. Keep explicit zeros and omit unreviewed pairs. Average the
positive parts by choice, then by dimension, then across dimensions to get
`P`. Let `M` be the strongest negative magnitude, or zero when absent.
Remove exactly one occurrence of that magnitude. Let `R` be the sum of the
squares of all remaining negative magnitudes and `B = 2 − M`. The approved
score is `P − M − B × R / (B + R)`. The individual edge bounds do not
clip the aggregate.

For the isolated pilot, use +0.75 for portrait and −0.25 for landscape
to realize the approved unit contrast with the format pair alone. Use
−0.90 for reading as a separate stress input. These values are provisional
test inputs. They do not set catalog defaults or imply author approval of
absolute weights. The two-format targets apply only to the isolated pair.

## Native pilot results

The [weighted selection ABI](weighted-selection.md) ranked and sampled real
2.5.2 drafts in the isolated Windows x64 Release candidate. The domain is
limited to 64 supplied alternatives. Ranking covers only the supplied set.
The DLL evaluates each candidate before scoring. Neither global optimization
nor integration with the shipping applications was tested in this pilot.

| Mode | Portrait target | Portrait draws out of 32,768 | Observed share |
| --- | ---: | ---: | ---: |
| Low | 98% | 32,082 | 97.91% |
| Normal | 85% | 27,789 | 84.81% |
| High | 65% | 21,237 | 64.81% |
| Chaos | 50% | 16,294 | 49.73% |

The coordinator independently reproduced the four counts for seeds 0 to
32,767 and reran the ABI tests with 50,000 seeds per mode. With seven
eligible formats, five unreviewed, the normal-mode probability for portrait
was 39.40%. The restricted two-format comparison remained at 85%.

In a separate portrait-only comparison, the only alternatives were reading
and leaving the action unset. Reading appeared in 0.68% of low-temperature
draws, 9.78% at normal, 31.15% at high and 49.73% in Chaos. These results
depend on the provisional weights and do not estimate catalog-wide frequency.

Of eight combinations of format, reading and camera, the four seated-camera
cases were blocked. The full-body camera ranked portrait alone (+0.75),
landscape alone (−0.25), portrait with reading (−0.525) and landscape with
reading (−0.95914), in that order. Reading redirected attention and the
suppressed gaze contributed nothing. In the separate occupied-hands control,
only the alternative without reading was eligible.

All six CTest groups passed. The SDK smoke and all 80 historical rebases
also passed. The candidate and installed SDK both report
0.1.0.1, ABI 1. Identify the candidate by the DLL SHA-256
`692b8043d5b88de0968edd749424dcb864dda71332c8c0d3750a5e6b2faf8c32`.
It remains under `build/cge-todo-003-native/sdk-candidate/` in the Engine
checkout. The workspace evidence directory
`Evidence/GraphEngine/Calibration/NativePilot/` contains `native-pilot.json`,
`sdk-verification.json` and `ctest.log`. The installed SDK and catalog
retained their original digests.

## Original eligibility evidence and replay

- Catalog reference `sha256:a910cbc66238b0e4b7bda8e8320a3f7bd7a78934edbba78e98dc6f7d50b44d1c`. Installed files are `SDKs/CatgirlGraphEngine/catalogs/2.5.2/{manifest,graph,scene25}.json`. The SDK's `cge_v1_graph_read` matched every installed vertex, edge and dimension record.
- Release SDK `0.1.0.1`, ABI 1. The CLI's app-local DLL and installed SDK DLL both had SHA-256 `f012f57c6107afe1f29ae50ca638d50037b277016446653d2b77973f7167fb3c`. The existing CLI exposed the evaluator and owner-local queries. The installed ABI exposed the graph, prefab application and Studio projection.
- The local scratch run under `%TEMP%/cge-todo-003-mirror-selfie-jbujyit5` contains `verification.json`, `source-and-sdk.json`, `sdk-application.json`, and the named draft, request, evaluation, query and projection JSON files. It passed 21 evaluations, 16 queries including expected rejections, and seven Studio projections. The console checks ran in the background with isolated inputs and a system-only PATH.

To replay from the workspace root while the scratch data is available, run the existing Release CLI against the installed catalog.

```powershell
$pilot = Join-Path $env:TEMP 'cge-todo-003-mirror-selfie-jbujyit5'
$catalog = 'SDKs/CatgirlGraphEngine/catalogs/2.5.2'
$cli = 'CatgirlCLI/build/consolidated/bin/catgirl-scene25.exe'
& $cli --identity
& $cli $catalog evaluate (Join-Path $pilot 'draft-format-landscape.json')
& $cli $catalog evaluate (Join-Path $pilot 'draft-book-hands-occupied.json')
& $cli $catalog query (Join-Path $pilot 'draft-book-hands-occupied.json') (Join-Path $pilot 'request-book-blocked.json')
```

This original run covered declarations, field applicability and the SDK's text projection. Image output and physical hand allocation remain unevaluated.
