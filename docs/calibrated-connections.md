# Calibrated connections wire contract

`CGE_SCENE_CONNECTIONS` (13) is an ABI 1 operation of `cge_v1_scene_execute`. SDK 0.1.0.3 introduced connection authoring, and SDK candidate 0.1.0.4 adds `preview-update` and `update`. The input is a current `catgirl.scene-draft/1`. The request is an object with an `operation` from the table below. Results use `catgirl.scene-connections/1`.

SDK 0.1.0.5 accepts up to 1,024 reviewed edges per `catgirl.scene-preferences/1` document on operation 13. The scene draft and the complete request each have a separate 16 MiB UTF-8 input limit.

| Operation | Purpose |
| --- | --- |
| `browse` | Read a page of candidate destinations or existing relations for one vertex. |
| `preview` | Preview creation of a preference and show its score breakdown before and after. |
| `save` | Validate and create a preference in a new revision. |
| `preview-update` | Preview a change to one existing preference weight. |
| `update` | Validate and replace one existing weight in a new revision. |
| `cancel` | Return the unchanged saved state. |
| `remove` | Remove one authored preference and return a new revision. |
| `validate` | Check a saved preference set and return its canonical JSON serialization. |
| `apply` | Validate the saved set and return request members for weighted rank and sample. |

The SDK never writes, replaces or deletes a file. The caller owns persistence and passes its current saved document to each request. Both preview operations and cancel leave that document unchanged. Save, update and remove return a complete replacement for the caller to persist. A rejected operation has no replacement. The catalog, structural relations and visual manual links are read-only and independent of the saved preference set.

## Common fields

Requests may supply `preferences`, a [weighted preference document](weighted-selection.md#opt-in-preference-revision). Omission represents an empty state with revision null. `expectedRevision` is required for preview, save, preview-update, update and remove, and can be null only for the empty state. Save, update and remove require a distinct `nextRevision` using the existing revision label syntax. The caller must serialize access to its stored document or use an atomic compare-and-replace against the revision it passed. There is no server-side revision registry.

Every successful ABI dispatch returns an envelope with `schemaVersion`, `catalogRef`, `operation`, `status`, `revision`, and `reasons`. Status is `ok`, `blocked`, `unknown`, `stale`, `duplicate`, `missing` or `cancelled`. Reasons have `code`, `state`, `owner` and `field`. An invalid JSON shape, enum, weight or required member returns an ABI input error. A stale saved catalog, missing saved endpoint or expected revision mismatch returns `stale` without a replacement or weighted options. The draft itself must match the loaded catalog.

## Browse one origin

```json
{
  "operation": "browse",
  "source": "prefabs#/k:prefabs/id:mirror-selfie-full",
  "owner": "a",
  "view": "destinations",
  "axis": "catalog#/k:vars/k:format",
  "direction": "outgoing",
  "scope": "actor-scene",
  "query": "landscape",
  "offset": 0,
  "limit": 16
}
```

- `source` is a canonical graph vertex ID. `owner` is its scene context (`$scene` or an active character ID). When browsing from a scene choice, optional `actor` selects the counterpart for incoming actor-to-scene pairs. The sole active actor is used when unambiguous. With multiple or zero actors and no explicit counterpart, actor-to-scene eligibility is unknown.
- `view` defaults to `destinations`. `relations` reads incident catalog relations and authored preferences, with their actual direction. The engine enumerates one origin at a time. It does not build all possible pairs.
- `direction` defaults to `outgoing` for destinations and `all` for relations. Both accept `incoming`, `outgoing`, `undirected` and `all`. Only directed preference pairs have authorable destinations. `axis`, `scope`, `type` and `query` are optional filters. Search matches canonical IDs and graph labels with ASCII case folding. Scope filters use `actor`, `actor-scene` or `scene`. The only authored type is `preference`.
- `offset` defaults to zero. `limit` defaults to 16 and accepts 1–32. A page contains `rows`, `total`, `offset` and `nextOffset`, which is null after the last row. The `groups` array has `axis`, `label` and `count` for the matching dimensions before pagination. A null axis groups existing relations whose counterpart has no weighted dimension. Filter and page order are deterministic for fixed inputs. Eligibility is evaluated only for destination rows in the returned page.

Each row has `from`, `to`, `destination`, `label`, `axis`, `direction`, `scope`, `type`, `origin`, `eligibility`, `canAuthor`, `weight`, `importedTypes` and `reasons`. `origin` is `available`, `imported` or `override`. `eligibility` is `eligible`, `blocked`, `unknown` or `read-only`. A new destination is authorable only when eligible and absent from the authored set. A catalog default can be the target of a separate preference. It remains a catalog default. Catalog relation rows are read-only and never expose an imported weight as a reviewed weight.

A contextual probe applies scalar endpoints to a copy of the draft and evaluates them together with the existing scene model and lock rules. An already effective multiselect endpoint can participate. An unselected multiselect endpoint is reported as unknown. The probe does not infer missing pose, prop or physical rules. A scoped pair that the weighted ABI rejects is never authorable.

## Create or reset a preference

```json
{
  "operation": "preview",
  "owner": "a",
  "expectedRevision": null,
  "link": {
    "from": "prefabs#/k:prefabs/id:mirror-selfie-full",
    "to": "catalog#/k:vars/k:format/k:options/id:landscape",
    "scope": "actor-scene",
    "direction": "directed",
    "type": "preference",
    "weight": -0.25
  }
}
```

The edit `owner` belongs to the directed `from` endpoint. Use the same link for `save` and add `nextRevision`. The pair must be new and contextually eligible. Existing authored tuples `(scope, from, to)` return `duplicate`. Preview returns a `link` destination row and a `preview` object with `before` and `after` weighted score breakdowns for the same scoped candidate. The engine scores both with the existing weighted operation. Preview never returns a next revision.

To remove, pass the same link key without its `weight`, the current document, `expectedRevision` and `nextRevision`. Removal can reset an authored preference even when the current draft makes the pair dormant. An absent key returns `missing`. A successful removal exposes the original catalog relation or the previous absence.

At 1,024 saved edges, preview or save of a new key returns `blocked` with `preference-edge-limit`. Replacing or removing an existing key remains available under the usual rules. An input document with more than 1,024 edges returns `CGE_INVALID_ARGUMENT`.

Save, update, remove, cancel, validate and apply return `preferences` and `serialized` for the resulting saved state on success. `serialized` is the compact, deterministic UTF-8 JSON representation of that document as a string. For the implicit empty state both are null. Save, update and remove return their changed `link` row. Cancel accepts the current document and discards the detached preview with no revision change.

An apply request also returns `weightedOptions` containing exactly `preferences` and `preferenceRevision` for passing to operations 11 and 12. The implicit empty state returns an empty options object. Apply validates identities and structure independently of whether individual reviews are currently effective. The ranking operation still evaluates the supplied scene alternatives and only scores effective instances.

## Preview and update an existing weight

Use `preview-update` with the same request shape as `preview`, the current `preferences`, its `expectedRevision` and the proposed numeric `link.weight`. To save, send `update` with the same inputs and a distinct `nextRevision`. Use the canonical `from`, `to`, `scope` and `type` from the original preference and send `direction: "directed"`. A row's `incoming` or `outgoing` direction is relative to the browse source. The `owner` always belongs to `from`. In a destination browse, an `eligible` row with `origin: "override"` represents an existing review. `canAuthor` still refers to creation. A relations browse still reports saved preferences with the `saved-preference` reason. Use the update preview to confirm contextual eligibility.

```json
{
  "operation": "update",
  "owner": "a",
  "expectedRevision": "edit-fixture-1",
  "nextRevision": "edit-fixture-2",
  "preferences": {
    "schemaVersion": "catgirl.scene-preferences/1",
    "catalogRef": "sha256:a910cbc66238b0e4b7bda8e8320a3f7bd7a78934edbba78e98dc6f7d50b44d1c",
    "revision": "edit-fixture-1",
    "edges": [{
      "from": "prefabs#/k:prefabs/id:mirror-selfie-full",
      "to": "catalog#/k:vars/k:format/k:options/id:landscape",
      "scope": "actor-scene",
      "weight": -0.25
    }]
  },
  "link": {
    "from": "prefabs#/k:prefabs/id:mirror-selfie-full",
    "to": "catalog#/k:vars/k:format/k:options/id:landscape",
    "scope": "actor-scene",
    "direction": "directed",
    "type": "preference",
    "weight": 0.5
  }
}
```

Both operations return `preview.before` and `preview.after`, the complete weighted breakdowns for the same scoped candidate with the old and proposed weight. `link` shows the proposed row on success. `preview-update` keeps the current revision and omits `preferences` and `serialized`. `update` rechecks the pair and returns the breakdowns and a complete document at `nextRevision`. It changes only the matching weight and the revision, including when the caller submits the same weight. The preview is advisory. For persistent updates the caller compares the saved revision before replacing the file.

An absent authored key returns `missing`, including when the pair only has an imported default. Creation still returns `duplicate` for any existing authored key. A hard conflict, protected relation, lock or unknown contextual state retains the Engine reasons and yields no replacement or score preview. As with creation, weights must be finite values in `[-1, 1]`. An explicit zero stays reviewed with one contribution for this single-edge fixture. To reset to unreviewed, use `remove`.

The portable fixture is `tests/fixtures/calibrated-connection-weight-edit.json` in the Engine and `fixtures/calibrated-connection-weight-edit.json` beside this document in the SDK. It supplies the 2.5.2 `draft`, ordered connection `steps`, a `rankRequest` with two alternatives and expected results for create, edit, zero and reset. If a step has `usePreferencesFrom`, supply the named step's returned `preferences` as its request's `preferences` member. Merge the `weightedOptions` returned by `apply` into `rankRequest`. Sample uses the same options and alternatives plus `sampleParameters`.

## Limits

This contract is bounded by the Engine's weighted choice projection. Catalog migration, manual link persistence and production weight review are separate operations.
