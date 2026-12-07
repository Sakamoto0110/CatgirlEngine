# Weighted scene selection ABI

SDK 0.1.0.2 adds `CGE_SCENE_WEIGHTED_RANK` (11) and `CGE_SCENE_WEIGHTED_SAMPLE` (12) to `cge_v1_scene_execute` and retains ABI 1. Both read a current `catgirl.scene-draft/1` and take a separate request. Existing operations keep their existing contracts. The installed SDK 0.1.0.1 returns the existing unknown-operation error for these operations.

## Bounded domain

Each request supplies 1 to 64 alternatives, each with a unique ID and up to 16 assignments. All alternatives cover the same `(owner, axis)` slots. Duplicate canonical combinations are rejected. One alternative with an empty assignment list evaluates the fixed draft. The pilot permits up to eight active actors.

An assignment has `owner`, `axis` and `value`. Use `$scene` for a scene field and an active character ID for an actor field. Axis and value are canonical catalog graph IDs. Supported assignment axes are scalar catalog attributes declared in the scene field scopes, prefab selection and the two actor action fields. The action fields also accept a null value to clear the selected action or complement. Changes write only these fields. A prefab assignment selects the pose without applying prefab defaults. Multiselect catalog choices can participate in preferences when already effective in the draft. Wardrobe, interaction and custom-value axes are outside this assignment projection.

The engine resolves and applies each candidate separately to the same input. A locked field can only keep its existing choice. The scene evaluator determines applicability from the complete candidate draft. A requested value must be effective. Conflicts, suppressed action or interaction selections, and inapplicable selected cameras block the candidate. Other fixed selections may be dormant. They contribute no preference. An unknown result remains distinct from a known restriction. The legacy-compatible projection has insufficient coverage for weighted selection.

The domain is exhausted synchronously within the request bounds. This contract has no global search, cancellation, time limit or full-scene satisfiability guarantee. It covers the existing evaluator's declared rules. In particular, a feasible selection supplies no physical hand-allocation guarantee beyond those rules.

## Opt-in preference revision

Omit both `preferences` and `preferenceRevision` to use neutral scores. A request that supplies `preferences` must provide the matching `preferenceRevision`. A different catalog identity on either the draft or the preference set returns `CGE_CATALOG_MISMATCH`. Invalid schema identifiers, revision labels, duplicate rows and values outside the supported domain return `CGE_INVALID_ARGUMENT`.

The preference set is `catgirl.scene-preferences/1` with a `catalogRef`, a caller-assigned immutable `revision` label and at most 1,024 `edges` in SDK 0.1.0.5. SDKs 0.1.0.2 through 0.1.0.4 accept up to 128 edges. Rank and sample return `CGE_INVALID_ARGUMENT` for an oversized document. The scene draft and request each have a separate 16 MiB UTF-8 input limit.

The engine verifies the expected revision label on each call. The caller persists revisions. Revision and alternative labels use up to 128 ASCII letters, digits, or the characters `-_.:`. Each row contains two canonical choices, a scope and a weight in [−1, +1]. The ordered canonical pair and scope identify a reviewed edge.

| Scope | Required direction and instantiation |
| --- | --- |
| `scene` | Scene choice to scene choice in the shared scene. |
| `actor` | Actor choice to actor choice for the same active actor. |
| `actor-scene` | Actor choice to scene choice, separately for each matching active actor. |

Both endpoints must be effective for an instance to contribute. Self-edges and pairs on the same scalar axis cannot contribute to the domain and are rejected. A reviewed zero contributes to the mean's denominator. An absent review contributes neither a weight nor a denominator entry. Existing graph edges, including prefab defaults and derived co-occurrences, supply no authored weight. A single authored row is instantiated once for each matching scope. No score or probability field is accepted from the caller.

### Example request

```json
{
  "alternatives": [
    {
      "id": "portrait",
      "assignments": [
        {
          "owner": "$scene",
          "axis": "catalog#/k:vars/k:format",
          "value": "catalog#/k:vars/k:format/k:options/id:portrait"
        }
      ]
    },
    {
      "id": "landscape",
      "assignments": [
        {
          "owner": "$scene",
          "axis": "catalog#/k:vars/k:format",
          "value": "catalog#/k:vars/k:format/k:options/id:landscape"
        }
      ]
    }
  ],
  "preferenceRevision": "example-1",
  "preferences": {
    "schemaVersion": "catgirl.scene-preferences/1",
    "catalogRef": "sha256:a910cbc66238b0e4b7bda8e8320a3f7bd7a78934edbba78e98dc6f7d50b44d1c",
    "revision": "example-1",
    "edges": [
      {
        "from": "prefabs#/k:prefabs/id:mirror-selfie-full",
        "to": "catalog#/k:vars/k:format/k:options/id:portrait",
        "scope": "actor-scene",
        "weight": 0.75
      },
      {
        "from": "prefabs#/k:prefabs/id:mirror-selfie-full",
        "to": "catalog#/k:vars/k:format/k:options/id:landscape",
        "scope": "actor-scene",
        "weight": -0.25
      }
    ]
  }
}
```

## Score and result

For each eligible alternative, group reviewed edge instances by the destination owner's dimension and choice. Average `max(w, 0)` within each choice, mean those choice averages within each dimension, and mean the dimension averages to obtain `P`. Empty groups are omitted. Let `M` be the largest negative magnitude, `R` the sum of the squares of the other negative magnitudes, and `B = 2 − M`. Remove exactly one occurrence of the maximum from the squared remainder. The penalty is `M + B × R / (B + R)`. The score is `P − penalty`, retaining values below −1.

The result schema is `catgirl.scene-weighted-selection/1`. It reports the catalog and preference revision, status, completeness, best ID, ranking and candidate records. Each record includes canonical assignments, status, reasons, original evaluator diagnostics, and a breakdown when eligible. Reasons are unique by state, owner, field and code. The breakdown contains `positiveAffinity`, `maximumNegative`, `remainingSquares`, `penalty`, `score`, contributing scoped edges and per-choice and per-dimension positive means.

- `SAT` means the entire explicit domain was evaluated and at least one candidate is eligible. `best` is the optimum over that domain. Equal scores use ascending alternative IDs.
- `UNSAT` means all supplied candidates are blocked.
- `UNKNOWN` means at least one supplied candidate remains unresolved. The ranking lists known eligible candidates only. `complete` is false, `best` is null and sampling emits no draws.

Sampling adds `temperature` and `seeds` request members. The default mode is `normal` and the default seed list is `[0]`. Supported modes are `low`, `normal`, `high` and `chaos`. The first three use softmax temperatures `1 / log(p / (1 − p))` at `p = 0.98, 0.85, 0.65`, respectively. Chaos selects uniformly from the same eligible candidates. Sampling returns a probability for each eligible candidate in a complete result and one draw ID per supplied unsigned 64-bit seed, in request order. The limit is 50,000 seeds per call.

The seed mapping takes the first SplitMix64 output and uses its upper 53 bits as a uniform fraction. Sampling intervals follow ascending alternative IDs, independent of input order or score ranking. A repeated seed and the same domain and preference inputs repeat the selection. Hard blocks and locks filter the pool in all modes.
