# DiffSinger Architecture Contract for DSSP API v1

This document specifies the architecture-specific payloads, parameter definitions, and validation rules for the `diffsinger` synthesis architecture (`arch = "diffsinger"`) under the [DSSP API v1.0 Specification](../api/protocol.md) and its machine-readable schema [openapi.json](../api/openapi.json).

## 1. Architecture Identity and Metadata

- **Architecture ID**: `diffsinger`
- **Group `archSpecificInfo`**: Empty JSON object (`{}`). All shared language, duration, parameter pipeline, output audio, and mixing capabilities are exposed through standard `GroupMetadata` fields.

## 2. Parameter Definitions

`ArchitectureMetadata.parameters` defines the complete set of DiffSinger normalized parameters as an ordered array in the canonical display order listed in the table below. Every parameter exchanges values in `[0, 1]`. Each group exposes only the subset supported by its models in `GroupMetadata.parameterPipeline`, preserving the subsequence order of `ArchitectureMetadata.parameters`.

| Parameter ID | Default (`x`) | Physical Range | Display Mapping (`x` to display) | Fill Mode | Baseline | Fallback | Decimals |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `pitch` | `0` | `0` to `12800` cents | `12800 * x` | `no` | Hidden | `false` | `3` |
| `expressiveness` | `1` | `0` to `1` | `x` | `bottom` | Hidden | `true` | `3` |
| `energy` | `1` | `-96` to `0` dB | `-96 * (1 - x)^0.8` | `bottom` | Hidden | `false` | `3` |
| `breathiness` | `1` | `-96` to `0` dB | `-96 * (1 - x)^0.8` | `bottom` | Hidden | `false` | `3` |
| `voicing` | `1` | `-96` to `0` dB | `-96 * (1 - x)^0.8` | `bottom` | Hidden | `false` | `3` |
| `tension` | `0.5` | `-10` to `10` | `10 * sign(a) * (1 - (1 - abs(a))^0.7)`, with `a = 2 * x - 1` | `bottom` | Hidden | `false` | `3` |
| `mouth_opening` | `0` | `0` to `1` | `x` | `bottom` | Hidden | `false` | `3` |
| `gender` | `0.5` | `-1` to `1` | `2 * x - 1` | `baseline` | Shown (`0.5`) | `true` | `3` |
| `velocity` | `0.5` | `0.5` to `2` | `2^(2 * x - 1)` | `baseline` | Shown (`0.5`) | `true` | `3` |
| `tone_shift` | `0.5` | `-1200` to `1200` cents | `2400 * x - 1200` | `baseline` | Shown (`0.5`) | `true` | `0` |

Notes on parameter semantics:

- `pitch` values equal to `0` indicate unvoiced frames. Positive values represent MIDI pitch in cents.
- `tone_shift` offsets the effective pitch passed to variance and acoustic stages while preserving the unshifted pitch curve for vocoder F0 alignment.
- Values outside `[0, 1]` in input parameter arrays violate the request schema and are rejected with HTTP `400`.

## 3. Request Options (`context.archExtra`)

`context.archExtra` must be a JSON object when provided. Omitting `archExtra`, supplying `{}`, or omitting individual properties selects the default values.

| Field | Type | Constraints | Default | Scope |
| --- | --- | --- | --- | --- |
| `steps` | object | Optional object containing stage sampling step counts. | `{"pitch": 20, "variance": 20, "acoustic": 20}` | Stage diffusion sampling |
| `steps.pitch` | integer | Positive signed 64-bit integer (`>= 1`). | `20` | Pitch prediction |
| `steps.variance` | integer | Positive signed 64-bit integer (`>= 1`). | `20` | Variance parameter prediction |
| `steps.acoustic` | integer | Positive signed 64-bit integer (`>= 1`). | `20` | Acoustic spectrogram synthesis |
| `depth` | number | Finite number in `[0, 1]`. | `1` | Acoustic synthesis shallow diffusion depth |

Example `defaultArchExtra`:

```json
{
  "steps": {
    "pitch": 20,
    "variance": 20,
    "acoustic": 20
  },
  "depth": 1
}
```

Servers may publish the corresponding JSON Schema (Draft 2020-12) in `ArchitectureMetadata.archExtraSchema`:

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "type": "object",
  "title": "DiffSinger synthesis options",
  "description": "Architecture-specific sampling options for DiffSinger synthesis.",
  "properties": {
    "steps": {
      "type": "object",
      "title": "Sampling steps",
      "description": "Diffusion sampling step counts for each synthesis stage.",
      "properties": {
        "pitch": {
          "type": "integer",
          "title": "Pitch steps",
          "description": "Sampling step count for pitch prediction.",
          "minimum": 1,
          "default": 20
        },
        "variance": {
          "type": "integer",
          "title": "Variance steps",
          "description": "Sampling step count for variance parameter prediction.",
          "minimum": 1,
          "default": 20
        },
        "acoustic": {
          "type": "integer",
          "title": "Acoustic steps",
          "description": "Sampling step count for acoustic spectrogram synthesis.",
          "minimum": 1,
          "default": 20
        }
      }
    },
    "depth": {
      "type": "number",
      "title": "Shallow diffusion depth",
      "description": "Shallow diffusion depth for acoustic synthesis, between 0 and 1.",
      "minimum": 0,
      "maximum": 1,
      "default": 1
    }
  }
}
```

## 4. Singer Metadata and Options (`archSpecificInfo` and `extra`)

### 4.1 `SingerInfo.archSpecificInfo`

`SingerInfo.archSpecificInfo` is an object containing a `speakers` array in declaration order:

```json
{
  "speakers": [
    { "id": "main", "name": "Main voice" },
    { "id": "soft", "name": "Soft voice" }
  ]
}
```

- Each entry contains a nonempty string `id` and a localized string `name` selected using `Accept-Language` (falling back to `id` if no display name is available).
- Only logical speakers supported across every speaker-embedding stage of the singer are included.
- Single-speaker models without selectable logical speakers return `{"speakers": []}`.

### 4.2 `SingerInfo.defaultExtra` and `Singer.extra`

`Singer.extra` must be a JSON object when provided:

```json
{
  "speaker": "main"
}
```

- `defaultExtra.speaker` is the first entry's `id` in `archSpecificInfo.speakers`, or `""` if `speakers` is empty.
- If `speakers` is nonempty, `extra.speaker` (when present) must match one `id` in `speakers`. An empty or unknown speaker value is rejected with HTTP `422` (`urn:dssp:error:resource-not-found`).
- If `speakers` is empty, `extra.speaker` must be `""` or omitted.

Servers may publish the corresponding JSON Schema (Draft 2020-12) in `SingerInfo.extraSchema` using localized `oneOf` entries for selectable speakers:

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "type": "object",
  "title": "DiffSinger singer options",
  "description": "Singer-specific options for DiffSinger synthesis.",
  "properties": {
    "speaker": {
      "type": "string",
      "title": "Speaker",
      "description": "Logical speaker selected for the singer.",
      "default": "main",
      "oneOf": [
        { "const": "main", "title": "Main voice" },
        { "const": "soft", "title": "Soft voice" }
      ]
    }
  }
}
```

## 5. Score and Stage Validation Rules

- **Onset requirement**: Every non-rest `normal` note must contain at least one phoneme, and at least one phoneme in that note must have `onset = true`. Phonemes preceding the first `onset = true` belong to the anticipation segment before the note start.
- **Reserved tokens**: Package-declared reserved tokens (typically `SP` for silence and `AP` for breath) are treated as rest pronunciations. If a reserved note has an empty `phonemes` array, the pronunciation token itself is used as the single phoneme. Reserved tokens other than `SP` (such as `AP`) are audible and do not mark a piece as silent.
- **Slur rules**: A `slur` note must immediately follow a contiguous non-rest singing note with `position.gap = 0` and an empty `phonemes` array.
- **Pitch prediction**: Requesting a nonempty `retake` for `pitch` requires `pieceDuration > 0`.
- **Silent audio shortcut**: A piece with `pieceDuration = 0` or containing only `SP` silence produces silent audio of duration `pieceDuration` without invoking acoustic or vocoder inference.
