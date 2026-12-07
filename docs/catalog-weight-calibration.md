# Catalog-wide preference calibration

[CGE-TODO-005](../TODO.md#coordinate-iterative-weight-calibration-in-chat)
belongs to [CGE-RM-001](../ROADMAP.md#weighted-compatibility-for-scene-selection).
The proposed thresholds and indexed storage design need pilot evidence.
The author requested an interim capacity increase in 005.3 and authorized
the first experimental pass. No production adoption or SDK promotion is implied.

## First pass scope

Use the 105 prefabs against 132 options per prefab across format, camera,
gaze, primary action and background. Add the 1,372 current graph pairs
that meet the projection and direction tests. Deduplicating 329 shared
keys gives 14,903 keys for independent assessment. This larger first
pass supersedes the proposed small pilot size below. Keep judgments
that depend on unrepresented conditions out of global preferences.

Compare the same alternatives and selection seeds with and without
preferences. Track the change rate on all trials. Separately select 35
changed pairs for 70 distinct single-character images. Verify effective
choices against Studio prompts, provider inputs and outputs. The two images
in a pair share a selection seed, which does not fix the image generator's
randomness. Visual examples illustrate prompt adherence, not effect size.

## 005.1 Inventory and coverage

Pin the 2.5.2 manifest, graph, rules, Engine build, approved author judgments
and existing manual overrides. Use a separate immutable baseline for replay.
The measured catalog reference is
`sha256:a910cbc66238b0e4b7bda8e8320a3f7bd7a78934edbba78e98dc6f7d50b44d1c`.
The 0.1.0.4 candidate is the reference for editing. The installed 0.1.0.2
remains a compatibility control.

| Read-only census on 2026-12-06 | Count |
| --- | ---: |
| Graph vertices / imported edges / containment edges | 7,387 / 13,266 / 7,386 |
| Dimensions / choice occurrences across dimensions | 93 / 1,251 |
| Dimensions recognized by the weighted projection / outside it | 57 / 36 |
| Unambiguous actor / scene endpoints | 514 / 173 |
| Same-actor directed pairs | 246,988 |
| Actor-to-scene directed pairs | 88,922 |
| Scene-to-scene directed pairs | 20,742 |
| Total structurally possible keys in the current projection | 356,652 |

Reproduce from `SDKs/CatgirlEngine/catalogs/2.5.2` in the workspace.
Verify the manifest hashes. Apply [WeightedField](../src/Scenes/SceneModel.cpp)
to each dimension and [Fields, DirectionScope and CanCoOccur](../src/Weights/WeightedSelection.cpp)
to its choices. Exclude ambiguous IDs, self-pairs, scene-to-actor direction
and different options of the same scalar field. Allow different options of
one multiselect field at this stage. The result counts directed keys before
scene validation. It includes 68,751 keys touching a multiselect field.
Existing graph edges are neither the candidate list nor preference labels.
For example, the selfie has 686 other browse destinations, of which 104
are other mutually exclusive prefabs. This leaves 582 structural candidates
before any context test.

Inventory all 93 dimensions, even those with no current SDK support. The
36 outside the projection are 33 outfit dimensions, scene accent color,
interaction and response. Another 29 color IDs are shared by hair dye
and accent color in the current projection. Use axis-qualified identities
to distinguish those roles. Recalculate counts when the projection changes.
Track free text, custom colors and cross-actor relationships separately.
An open-ended value space needs a declared policy or a documented limit.

For each source, list outgoing candidates in stable pages. Record a disposition
for every key, including unsupported, unresolved, proven impossible, applicable
in at least one tested context, or pending review. Keep per-context results
separate. A blocked draft cannot establish a universal exclusion. Inspect
reverse directions together and justify both if both can contribute. Never
mirror one judgment automatically. Do not create graph edges for the census.

## 005.2 Context and meaning

Read each endpoint's own context first. Preserve its origin, description,
field, parent, default settings, intended use, prerequisites, resources,
actor role and dependent fields when present. Also capture effective scene
facts and the other endpoint's context. An item may have no attached context.
Distinguish a genuinely unconditional case from missing evidence. Keep text
used to explain a judgment separate from conditions the Engine can evaluate.

Propose a base key of scope and two directed, axis-qualified choices. A
conditional rule adds a canonical predicate over effective facts. Store the
predicate, weight, rationale, evidence, confidence, round, reviewer and prior
revision. A context-only judgment needs no invented global weight.

1. Apply hard rules, locks and applicability first. Dormant choices do not
   contribute. An unresolved eligibility result follows the current UNKNOWN
   contract. A negative weight cannot authorize an impossible combination.
2. Evaluate conditions per owner and candidate after the scene is resolved.
   Use effective values, including implied defaults. Keep scene, same-actor
   and actor-to-scene scopes separate. Do not leak one actor's context to another.
3. If one matching condition strictly implies the others, it replaces the
   general judgment for that instance. Otherwise use the sole matching rule
   or the unconditional base when all conditions are known false. Reject
   conflicting overlaps before release. Resolve them with an explicit joint
   condition or a documented author decision. Never add base and override.
4. If required facts are missing and could change the winner, flag the case
   for review. Do not silently choose a base or manufacture a zero. With no
   applicable preference, omit the contribution. A reviewed zero still counts.
5. Explain the winning condition, matched facts, displaced base and owners.
   Preserve the approved hierarchical positive mean, quadratic saturating
   penalty and temperature semantics. Confidence never scales weight.

| Example | Decision to test |
| --- | --- |
| Mirror selfie and format | Prefer portrait to landscape at fixed framing. Do not project that judgment onto every pose. |
| Mirror selfie and reading | Unusual but potentially feasible. Check attention and hand use. The current evaluator does not allocate a phone hand. Flag missing physical evidence. |
| Reading and a pose that occupies both hands | Preserve a proven conflict, including in Chaos. |
| A context-dependent item | Compare two valid drafts changing only the governing fact. If the preference reverses, retain separate supported conditions. |
| A shared color | Compare identical color IDs in hair dye and accent fields. Require independent keys and explanations. |

Test absent context, known false, unknown, overlapping rules, nested rules,
actor swaps, locks, dormant actions and multiple simultaneous negatives.
Use representative drafts and minimal changes around actual prerequisites.
Avoid a Cartesian expansion over unrelated scene fields.

## 005.3 Scale the Engine before mass production

Through 0.1.0.4 the [v1 contract](weighted-selection.md) capped one complete
preference document at 128 rows. [MaxReviews](../src/Weights/WeightedSelectionInternals.hpp)
is enforced in ranking, sampling and [connection editing](../src/Weights/CalibratedConnections.cpp).
The current scorer scans reviews for each candidate and checks actor-scoped
rows per actor. The schema also rejects a second row for the same scoped
pair. Splitting work into review batches does not solve either runtime limit.

Propose a versioned, immutable catalog-bound revision loaded once. Index
rules by canonical endpoint, scope and relevant context fields. Query from
the smaller effective set, deduplicate candidate rule IDs, resolve conditions
and aggregate all applicable contributions together in deterministic order.
Keep editable exceptions in a revision-checked overlay. Preserve single-pair
preview, cancel, atomic save, reset, undo through prior revisions and v1 imports.
Define whether reset reveals a batch baseline or removes a judgment entirely.
Show those actions separately when both are possible.

Compare the index with exhaustive evaluation on small sets, at 127, 128 and
129 rows, at larger synthetic sizes and at the measured full inventory.
Keep malformed input and resource safeguards. Measure load time, peak memory,
candidate latency, inspector responsiveness and edit latency against 004.
Require parity across DLL, Explorer, CLI and Studio before use. Do not
average scores across pages or concatenate independently normalized draws.
The requested interim limit of 1,024 rows applies to the entire v1 document.
Each row records one directed preference for a scope. One stored rule can
produce a contribution for each applicable actor. The same rule does not
need a row per actor. The final store should have no fixed small global
row ceiling. Bound page size, per-request resources and update transactions
independently. Reject an incomplete evaluation explicitly rather than
silently dropping contributions when a resource budget is exhausted.
The separate 64-alternative, 16-assignment and eight-actor request bounds
still apply to v1. A larger search domain needs its own validation.

## 005.4–005.6 Generation, audit and convergence

The coordinator owns the manifest, canonical IDs and write access to the
merged revision. Use separate chats for generation and blind review.
Keep batches disjoint by source, destination dimension and scope. Preserve
all contextual variants of the same key together. Resume by input hash and
invalidate affected judgments when item context, rules or catalog change.

1. Start with a proposed 100–200 stratified judgments covering approved
   examples, strong and weak negatives, positive and neutral cases, missing
   context, ambiguous values and a few large families. Include hidden repeat
   cases and hold out scenes for validation. Estimate time, cost and
   disagreement rates before choosing production batch sizes.
2. Use a shared rubric. Positive means preferred, negative means plausible
   but unusual, and zero requires an explicit judgment of neutrality.
   Reserve extremes for strong evidence. Mark insufficient evidence as
   unreviewed. Never infer an author's preference from graph degree or
   the demonstration weights. Distinguish author decisions from proposals.
3. Two chats independently assess each candidate from the same evidence.
   Record a signed weight, context, reason and confidence for each. Start
   with high, medium and low confidence based on the quality of evidence.
   Agreement alone cannot turn an unsupported claim into high confidence.
4. Compare judgments. Always recheck sign changes, conflicting contexts,
   blocking decisions, low confidence, scope conflicts, extreme weights and
   numerical disagreements above a proposed 0.20. A separate adjudicator
   reviews disputed cases. Send only material unresolved choices to the
   author. Protect author edits from automated replacement.
5. Expand in waves across pose, action, gaze, camera and format, then
   background, setting, appearance, accessories and multiselects. Qualify
   outfit, interaction, response and cross-actor support before using those
   domains. Finish with cross-family coverage and the reverse-direction audit.
   For repetitive families, explicit reviewed group rules may reduce work.
   Prove their exact expansion and audit exceptions before counting coverage.
6. Repeat disputed cases and a stratified sample of accepted cases with new
   blind review. Proposed stopping rule: two rounds with no unresolved
   critical disagreement, at least 95% of the repeat sample within 0.10
   and no sign or context regression on author anchors. After three
   unsuccessful rounds, isolate unresolved cases for a human decision.
   Publish actual counts by domain, scope, condition and confidence. Report
   incomplete coverage explicitly, including unsupported endpoints.

## 005.7 Reconcile and adopt

### Pass01 follow-up on sparse coverage

Among 1,307 Normal switches, 193 alternatives had a higher score after
losing only positive contributions. In 50 others, adding only positive
contributions reduced the score. In the first visual pair the full camera
contributes +0.90 in both arms. A +0.41 camera-to-portrait contribution
lowers the two-dimension mean to 0.655. The other format lacks that
contribution and scores 0.90. The linked focus change does not establish
a direct preference for face focus.

Keep this as a regression case. Compare equally covered alternatives
against sparse ones, holding negatives and eligibility fixed. Measure
changes in selection, effective diversity, sensitivity to length and
explicit neutral judgments. Keep missing evidence distinct from a
reviewed zero. Record any revised formula as a separate experiment.

### Rollout evidence

Keep the inventory, context records, round inputs, judgments, disputes,
accepted revision, coverage matrix, replay commands and before/after reports
under `Evidence/GraphEngine/Calibration/Batch/` when execution starts.
Do not write the candidate to the source catalog.

Replay individual pairs and whole scenes across all four temperature modes,
using the same eligible alternatives, seeds and draft. Check preference-free
parity, directed duplicates, growing sequence length, saturation, repeated
weak negatives, diversity and systematic suppression of large families.
Verify the two-format targets only on the original controlled contrast.
Chaos ignores weights and respects exclusions. Compare eligibility, complete
breakdowns and reproducible draws across consumers where supported.

Report separately the proportion inventoried, engine-supported, reviewed,
adopted and deferred. Claim full coverage only for explicitly named scopes
with zero gaps. Reconcile with the [rollout criteria](../ROADMAP.md#acceptance-before-wider-rollout).
Require author approval of the candidate and known gaps, test rollback to
the prior immutable revision, then switch consumers together. Keep batch
execution in chat and individual corrections in Explorer.
