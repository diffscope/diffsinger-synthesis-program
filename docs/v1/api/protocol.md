# DiffScope Synthesis Platform (DSSP) API v1.0 Specification

The DiffScope Synthesis Platform (DSSP) API is a vendor-neutral HTTP protocol for singing voice synthesis and audio analysis. It defines discovery, capability advertisement, resource negotiation, streaming task execution, and staged synthesis and extraction contracts independent of any specific server implementation or synthesis engine.

The normative machine-readable schema for major version 1 is [openapi.json](openapi.json). Architecture-specific extensions and server implementation behaviors are specified separately.

## 1. Discovery, Versioning, and Capabilities

### 1.1 API Catalog and Major Versions

Major API versions are identified by the URL path prefix `/v{major}` (for example `/v1` and `/v2`). Breaking changes require a new major version. A server may host multiple major versions concurrently.

A server should expose the version-independent RFC 9727 API catalog at `/.well-known/api-catalog` with media type `application/linkset+json; profile="https://www.rfc-editor.org/info/rfc9727"`. The catalog lists each hosted major version root (`item`), its OpenAPI description document (`service-desc`), and optionally human-readable service documentation (`service-doc`). Clients discover documentation target URLs from these link relations rather than assuming fixed paths.

Example `/.well-known/api-catalog` response:

```json
{
  "linkset": [
    {
      "anchor": "/.well-known/api-catalog",
      "item": [
        { "href": "/v1" }
      ]
    },
    {
      "anchor": "/v1",
      "service-desc": [
        {
          "href": "/v1/openapi.json",
          "type": "application/json"
        }
      ],
      "service-doc": [
        {
          "href": "/v1/docs/index.html",
          "type": "text/html"
        }
      ]
    }
  ]
}
```

Clients select the highest major version supported by both the client and the server. If a client supports major version 2 and the server advertises only `/v1`, the client operates against `/v1`. If a client supports major version 1 and the server hosts both `/v1` and `/v2`, the client operates against `/v1`.

### 1.2 Minor Versions and Evolution Rules

Within a major version, `GET /v1/info` reports `apiVersion.major` and `apiVersion.minor` as integers. Minor revisions are strictly additive and backward-compatible within the same major version.

Allowed changes in a minor revision:

- Adding new endpoints.
- Adding optional fields to request payloads whose absence preserves prior behavior.
- Adding new fields to response payloads.
- Adding new optional capability flags.

Prohibited changes in a minor revision:

- Removing or renaming existing endpoints, query parameters, or JSON fields.
- Changing the type, unit, coordinate system, or semantics of an existing field.
- Making a previously optional request field required.
- Emitting newly defined enum values in responses unless the client explicitly negotiated support for them.

Forward and backward compatibility requirements:

- Clients must ignore unrecognized fields in JSON responses.
- Servers should ignore unrecognized fields in JSON requests unless a field belongs to an explicitly validated extension object such as `archExtra` or `extra`.
- Clients should inspect `apiVersion.minor` and `capabilities` from `GET /v1/info` before calling endpoints or relying on optional request fields introduced after minor version 0, rather than relying on silent server fallback.

### 1.3 Capability Subsets

A server implementation may support a subset of the DSSP API. `GET /v1/info` declares supported modules in `capabilities`:

- `capabilities.synthesis`: Whether synthesis discovery and generation endpoints are available.
- `capabilities.extraction`: Whether audio extraction discovery and processing endpoints are available. Specific available capabilities (`note`, `tempo`, `pitch`, `separation`) are discovered through `GET /v1/extractors`.
- `capabilities.streaming`: Whether task endpoints accept `Accept: application/x-ndjson`.
- `capabilities.media`: Optional server-wide `inputSchemes`, `outputSchemes`, and `maxPayloadBytes`.

When an unsupported module endpoint is requested, the server returns HTTP `404` or `501` with `application/problem+json`. An optional `server` object in `GET /v1/info` identifies the server software name and version for diagnostics without altering protocol behavior.

## 2. Identifiers, Transport, and Localization

### 2.1 Opaque Identifiers

Identifiers for architectures (`arch`), groups (`group`), singers (`singer`), and extractors (`extractor`) are arbitrary nonempty UTF-8 strings defined by the server or underlying backend. Identifiers may contain slashes (`/`), colons (`:`), equals signs (`=`), spaces, dot segments (`..`), or non-ASCII characters.

To avoid path-segment decoding and normalization conflicts across HTTP servers and reverse proxies, all resource identifiers are transmitted exclusively in URL query parameters (using standard percent-encoding) or in JSON request bodies. Clients must preserve identifiers verbatim and must not parse structure out of them unless implementing an architecture-specific extension.

### 2.2 Request Payloads and Localization

All `POST` endpoints accept `Content-Type: application/json` (optionally with `charset=utf-8`) encoded in UTF-8. Requests with any other media type are rejected with HTTP `415`.

Display text (such as architecture names, parameter display names, singer names, language display names, demo audio titles, extractor names, and error messages) is localized according to the HTTP `Accept-Language` request header. Responses whose content varies by locale include `Vary: Accept-Language`.

`Accept-Language` affects display text only. It never selects the singing language, machine-readable identifiers, parameter keys, track names, or numeric wire formats.

## 3. Error Model

All HTTP error responses (`4xx` and `5xx`) generated by the application use RFC 9457 Problem Details with `Content-Type: application/problem+json`. The same `ProblemDetails` object is used as the `data` member of NDJSON `error` events.

```json
{
  "type": "about:blank",
  "title": "Bad Request",
  "status": 400,
  "detail": "Request fields do not conform to the API schema",
  "errors": [
    {
      "pointer": "/input/pieceDuration",
      "errorType": "minimum",
      "detail": "Number is below the allowed range"
    }
  ]
}
```

Every `ProblemDetails` payload includes `status`, `title`, and `detail`. The `type` member defaults to `"about:blank"` when omitted. When `type` is `"about:blank"`, `title` matches the standard HTTP status phrase (or its localized equivalent) and the error carries no additional machine-readable semantics beyond `status`.

### 3.1 Contract Error Responses

| HTTP Status | Problem `type` | Condition |
| --- | --- | --- |
| `400` | `"about:blank"` | Malformed JSON or request query/body schema violation. Servers may attach an `errors` array of `FieldIssue` records (`pointer` and `detail` required, `errorType` optional) for field-level diagnostics. |
| `404` | `"about:blank"` | Requested catalog resource (`id`, `arch`, `group`) or unimplemented endpoint does not exist. |
| `422` | `urn:dssp:error:resource-not-found` | A resource referenced in a `POST` request body (`arch`, `singer`, `extractor`, or an architecture-specific speaker) does not exist on the server. |
| `422` | `urn:dssp:error:unsupported-capability` | The selected group, language, or extractor does not support the requested stage, retake mode, mixing mode, language, or parameter. |
| `422` | `urn:dssp:error:unsupported-input-media` | Input `audioUrl` uses an unsupported scheme, format, sample rate, or channel count, or cannot be decoded. |
| `422` | `urn:dssp:error:unsupported-output-media` | Server cannot satisfy the client's output media preferences (`acceptableFormats`, `acceptableSchemes`, `acceptableSampleRates`, `acceptableChannelCounts`). |
| `422` | `urn:dssp:error:limit-exceeded` | Request input or generated output exceeds server duration or container size limits. |
| `422` | `"about:blank"` | General domain or score validation failure not covered by the actionable categories above (for example invalid slur placement, missing onset, notes exceeding `pieceDuration`, missing `audioDependencies`, invalid `mix` weights, or invalid `archExtra` or `extra`). |

Servers should emit the standard `urn:dssp:error:*` types above whenever the corresponding `422` condition occurs so clients can apply targeted recovery strategies (such as prompting for a replacement singer, adjusting retake scope, resampling input audio, relaxing output preferences, or splitting long content into segments).

### 3.2 HTTP Transport and Operational Errors

Standard RFC 9110 transport and operational status codes apply across the service with `type = "about:blank"` without being repeated per operation in the OpenAPI schema:

- `401` and `403` for authentication and authorization failures.
- `405` for unsupported HTTP methods.
- `406` strictly for HTTP `Accept` header content negotiation failure (for example requesting an unsupported HTTP response media type on a task endpoint).
- `413` for oversized request payloads.
- `415` for request bodies whose `Content-Type` is not `application/json`.
- `429` and `503` (with `Retry-After`) for rate limits, overload, or maintenance.
- `500` for unexpected internal server or backend execution failures.

When the application handles a transport error or catches an unexpected internal failure (`500`), it serializes the response (and any in-stream NDJSON `error` event) as `ProblemDetails` with `type = "about:blank"`. Clients must also handle non-JSON `5xx` responses returned by reverse proxies or gateways.

### 3.3 Type Namespaces and Extensibility

- The `urn:dssp:error:*` namespace is reserved exclusively for the DSSP API specification. Server implementations must not define private subtypes under `urn:dssp:error:*`.
- A server implementation with vendor-specific error conditions should use `"about:blank"` when programmatic client branching is unnecessary, or define a URI under its own controlled namespace (RFC 9457 recommends an `https://` URI under a vendor-controlled domain, or a URN outside `urn:dssp:`).
- Clients must handle any unrecognized `type` URI by falling back to `status`, presenting `detail` (or `title`), and inspecting `errors` if present.

## 4. Streaming Responses

### 4.1 Response Representation Negotiation

Task endpoints (`POST /synth/pronunciation`, `/synth/phoneme`, `/synth/duration`, `/synth/parameter`, `/synth/audio`, `/extract/note`, `/extract/tempo`, `/extract/pitch`, and `/extract/separation`) support both `application/json` and `application/x-ndjson` on the same URL with the same request body.

- `Accept: application/x-ndjson` requests an NDJSON event stream.
- `Accept: application/json` requests a single JSON response.
- If both are acceptable, selection follows RFC 9110 content negotiation with quality values (`q`). If `Accept` is absent or contains only `*/*`, the server selects `application/json`.
- If a server reports `capabilities.streaming=false` and the client accepts only `application/x-ndjson`, or if neither media type is acceptable, the server returns HTTP `406`.
- Task responses include `Vary: Accept, Accept-Language`.
- Streaming responses should include `Cache-Control: no-store` and `X-Accel-Buffering: no` to prevent proxy buffering.

### 4.2 Pre-Stream and In-Stream Failures

Synchronous failures detected before streaming headers are committed (such as authentication failure, `406` representation negotiation, `415` media type rejection, `400` malformed JSON or schema validation failure, or immediate synchronous rejection) return standard HTTP `4xx` responses with `Content-Type: application/problem+json`.

Once a server commits HTTP `200` with `Content-Type: application/x-ndjson; charset=utf-8`, any subsequent failure is emitted as a terminal `error` event whose `data` payload is a `ProblemDetails` object.

### 4.3 NDJSON Event Format and State Machine

An `application/x-ndjson` response is a UTF-8 sequence of JSON objects, one object per line terminated by LF (`\n`). Embedded line breaks inside JSON strings are escaped.

Each line has the envelope `{"event": "<name>", "data": <payload>}`. The `data` member is omitted for `queue` and optional for `progress`.

| Event | `data` | Meaning | Allowed Next Events |
| --- | --- | --- | --- |
| `queue` | Absent. | The task is queued awaiting execution resources. Disconnecting in this state does not discard unfinished work. | `queue`, `progress`, `result`, `error` |
| `progress` | Optional `{"value": <number in [0, 1]>}`. Absent `data` is equivalent to `{"value": 0}`. | The task is processing. Values are monotonic and are for display only. | `progress`, `result`, `error` |
| `result` | Required. Complete `application/json` response body for the operation. | The task succeeded. | None (terminal). |
| `error` | Required. `ProblemDetails` object. | The task failed. | None (terminal). |

Rules:

- A stream may start with any event. `queue` and `progress` events are optional.
- A completed stream contains exactly one terminal event (`result` or `error`), followed by connection or stream end.
- Closing the connection before a terminal event does not indicate completion. A `progress` value of `1` does not replace a `result` event.
- Servers may periodically repeat the current `queue` or `progress` event as a keepalive heartbeat to prevent idle proxy timeouts. Clients must treat repeated identical events as idempotent keepalives.
- Closing the HTTP connection from the client signals task cancellation. Servers should stop ongoing backend work and release resources promptly upon disconnect.

Example `POST /synth/duration` stream:

```ndjson
{"event":"queue"}
{"event":"progress"}
{"event":"progress","data":{"value":0.5}}
{"event":"progress","data":{"value":1}}
{"event":"result","data":{"output":{"notes":[{"phonemes":[{"start":0.0}]}]}}}
```

## 5. Resource Negotiation and Media Transfer

Media assets (singer avatars, background images, demo audio, synthesized audio, extraction inputs, and separated tracks) are transferred as URI strings.

### 5.1 Negotiation Model

Resource negotiation follows a symmetric receiver-preference model:

- For **server-to-client** downloads (`GET /singer/avatar`, `GET /singer/background`, `GET /singer/demo-audio`, `POST /synth/audio`, `POST /extract/separation`), the client supplies its preferences (`acceptableFormats`, `acceptableSchemes`, and for audio `acceptableSampleRates` and `acceptableChannelCounts`), and the server selects a representation that satisfies all constraints.
- For **client-to-server** uploads (`POST /extract/*`), the server advertises its constraints in `ExtractorInfo.inputAudio`, and the client selects a representation that satisfies those constraints.
- To avoid unnecessary failed downloads, servers should also advertise their output capabilities in `capabilities.media`, `GroupMetadata.outputAudio`, and `SeparationExtractorInfo.outputAudio`. Clients can compute the intersection before issuing tasks.

### 5.2 Pattern Matching and Wildcards

- **Format lists (`acceptableFormats`)**: Ordered from highest to lowest preference. Each entry is a case-insensitive RFC 9110 media type or media range, optionally including parameters (for example `audio/wav; codecs=1`, `audio/wav`, `audio/flac`, `audio/*`, `*/*`). A media range with parameters matches only representations satisfying those parameters. A bare `type/subtype` without parameters matches any encoding within that container type. Wildcards such as `audio/*` or `*/*` may be placed at the end of a priority list to express preferred formats with fallback acceptance. Omitting the list or supplying an empty list is equivalent to `["*/*"]`.
- **Scheme lists (`acceptableSchemes`)**: Ordered from highest to lowest preference. Each entry is a case-insensitive URI scheme (such as `data`, `http`, `https`, `file`) or `"*"`. Omitting the list or supplying an empty list is equivalent to `["*"]`.
- **Sample rate lists (`acceptableSampleRates`)** and **channel count lists (`acceptableChannelCounts`)**: Positive integers ordered from highest to lowest preference. Omitting a list or supplying an empty list accepts any value.
- **Interaction with `preferredSampleRate` and `preferredChannelCount`**: In `AudioInputCapabilities`, `preferredSampleRate` (and optional `preferredChannelCount`) indicates the model's native input format so clients can avoid unnecessary resampling or channel conversion even when `acceptableSampleRates` or `acceptableChannelCounts` is empty. When an `acceptable*` list is nonempty, the corresponding `preferred*` value should appear in that list.

### 5.3 Negotiation Failure Status Codes

- If a server cannot produce an output representation matching the client's `acceptable*` constraints, the server rejects the request with HTTP `422` and problem type `urn:dssp:error:unsupported-output-media`. HTTP `406` is reserved strictly for HTTP `Accept` header content negotiation and is not used for application-level resource preferences.
- If a client uploads an input resource whose scheme, format, sample rate, channel count, or container is unsupported or unreadable by the selected extractor, the server rejects the request with HTTP `422` and problem type `urn:dssp:error:unsupported-input-media`.
- If an input or output exceeds server duration or container size limits, the server rejects the request with HTTP `422` and problem type `urn:dssp:error:limit-exceeded`.

### 5.4 URI Scheme Semantics

- `data`: Self-contained RFC 2397 data URLs (typically base64-encoded, for example `data:audio/wav;base64,...`). Suitable for images and short audio clips without external storage. For large multi-track audio (such as full-song source separation), `data` URLs incur approximately 33% base64 size inflation and high memory usage inside JSON payloads.
- `http` / `https`: Remote or server-hosted resource URLs. Servers returning temporary `http`/`https` URLs should document their retention lifetime and whether authentication headers are required to retrieve them. Servers accepting `http`/`https` input URLs must enforce SSRF protections, size limits, and timeouts.
- `file`: Local filesystem URLs applicable only when client and server share the same host filesystem and trust boundary. Remote or multi-tenant servers must reject `file` URLs.

## 6. Synthesis Model and Workflow

Synthesis transforms score data through optional pronunciation conversion, optional phoneme conversion, optional phoneme timing prediction, parameter curve preparation, and audio rendering. Each request is stateless and supplies its complete context and stage inputs.

### 6.1 Discovery Hierarchy

1. **Architecture (`GET /architectures`, `GET /architecture?id=...`)**: Defines a synthesis engine family, its normalized parameter catalog (`parameters`), its default request options (`defaultArchExtra`), and an optional JSON Schema (`archExtraSchema`).
2. **Group (`GET /groups?arch=...`, `GET /group?arch=...&id=...`)**: Represents a shared synthesis pipeline whose member singers support identical singing languages, conversion modes, duration prediction, `parameterPipeline`, `audioDependencies`, `outputAudio` capabilities, and `mixable` policy. Standalone singers that do not share a pipeline belong to single-singer groups with `mixable=false`.
3. **Singer (`GET /singers`, `GET /singer?arch=...&id=...`)**: Identifies an individual voicebank, its owning `arch` and `group`, its `defaultLanguage`, singer-specific metadata (`archSpecificInfo`), default singer options (`defaultExtra`), and optional `extraSchema`. Media assets are retrieved via `GET /singer/avatar`, `GET /singer/background`, and `GET /singer/demo-audio`.

### 6.2 Parameter Definitions and Normalization

All synthesis parameter curves exchange values normalized to `[0, 1]`. `ArchitectureMetadata.parameters` is an ordered array of `ParameterDefinition` objects with unique `id` values. Each entry specifies its `id`, a localized `name`, and a normalized `defaultValue`.

The array order of `ArchitectureMetadata.parameters` defines the canonical display order for the architecture. To display the parameters supported by a group, clients preserve the subsequence order of `ArchitectureMetadata.parameters` filtered to the keys present in `GroupMetadata.parameterPipeline`.

An optional `presentation` object provides editor display hints (baseline display, area fill mode, fallback drawing, decimal places, prefix, suffix, and `AST` forward and inverse value-mapping expressions). If `presentation` or any of its fields is omitted, clients apply the schema defaults (`showBaseline=false`, `baselineValue=defaultValue`, `fillMode="no"`, `fallbackOnDefaultValue=false`, identity mapping `x`, empty prefix and suffix, `displayValueDecimalPlaces=2`).

### 6.3 Context, Extension Schemas, and Environment Tag

- `SingleSingerContext` (`{ arch, archExtra?, singer: { id, extra? } }`) is used by `POST /synth/pronunciation` and `POST /synth/phoneme`.
- `MultiSingerContext` (`{ arch, archExtra?, singers: [{ id, extra? }, ...] }`) is used by `POST /synth/env-tag`, `/synth/duration`, `/synth/parameter`, and `/synth/audio`, including for single-singer requests. Multiple sources must share one architecture and one group with `mixable=true`.
- Omitting `archExtra` or `singer.extra` selects `ArchitectureMetadata.defaultArchExtra` or `SingerInfo.defaultExtra` respectively.

When provided, `ArchitectureMetadata.archExtraSchema` and `SingerInfo.extraSchema` conform to **JSON Schema Draft 2020-12** (`https://json-schema.org/draft/2020-12/schema`). Extension schemas must be self-contained and must not require clients to fetch external URI `$ref` targets. Human-readable annotation keywords such as `title` and `description` should be localized according to `Accept-Language`. For labeled enumerations in generated forms, servers should represent choices as `oneOf` entries containing `const` and a localized `title`. Clients that encounter schema constructs they cannot render into structured controls should still validate against Draft 2020-12 or fall back to `defaultArchExtra` and `defaultExtra`.

`POST /synth/env-tag` returns an opaque `output.envTag` string representing the effective inference environment (architecture contract, runtime, model artifacts, speakers, and context options). Clients may use `envTag` as a cache key component: if `envTag` changes, cached synthesis outputs for that context must be invalidated.

### 6.4 Pronunciation and Phonemes

1. **Pronunciation (`POST /synth/pronunciation`)**: For languages with `pronunciationMode="full"`, the client sends note lyrics and language handles and receives a selected pronunciation and candidate list for each note. For `pronunciationMode="skip"`, the client supplies pronunciations directly.
2. **Phonemes (`POST /synth/phoneme`)**: For languages with `phonemeMode="full"` or `phonemeMode="token_only"`, the client sends each note's complete pronunciation and language handle.
   - `full` returns phoneme tokens and accurate `onset` flags.
   - `token_only` returns phoneme tokens without onset labeling. Clients must supply any `onset` flags required by subsequent stages.
   - `skip` indicates automatic conversion is unavailable. Clients supply phonemes directly, or omit them if the architecture does not require phonemes.
3. **Syllable Group Slicing**: Optional `syllableSliceStart` (inclusive, default `0`) and `syllableSliceEnd` (exclusive, default `M`) select syllable groups from a note's complete phoneme sequence. Group 0 starts at index 0 and includes any leading phonemes before the first `onset=true`. The second and every subsequent `onset=true` begin a new group. A nonempty sequence without `onset=true` forms one group (`M = 1`), and an empty sequence has `M = 0`. Negative indices add `M`, values below `0` clamp to `0`, and values above `M` clamp to `M`. If the resolved start is greater than or equal to the resolved end, an empty phoneme array is returned.

### 6.5 Score Assembly and Mixing

- **Note timing**: Each note specifies `position.gap` (seconds from the end of the preceding note, or from time `0` for the first note) and `position.duration` (seconds). Notes must fit within `pieceDuration` (seconds).
- **Note pitch**: `cent` is an integer in `[0, 12800]` (MIDI note number multiplied by 100).
- **Normal and slur notes**: `kind="normal"` begins a new pronunciation. `kind="slur"` continues the preceding note's pronunciation without introducing phonemes. A slur note cannot be the first note and must have `position.gap = 0` and an empty `phonemes` array. Each note retains its own `pronunciation` and `language` without encoding slur hyphens or syllable markers in strings.
- **Language fallback**: An empty `note.language` defaults to the primary singer's `defaultLanguage`. An empty `phoneme.language` inherits the owning note's resolved language.
- **Mixing (`mix`)**: Required in duration, parameter, and audio inputs. For a single singer, `mix.weights` may be empty while `mix.sampleRate` remains a positive number. For `N > 1` singers, `mix.weights` must be nonempty, and each row in `mix.weights` contains `N - 1` numbers in `[0, 1]` with sum at most `1`, corresponding to `singers[0]` through `singers[N - 2]`. The final singer `singers[N - 1]` receives weight `1 - sum(row)`. Rows are uniformly sampled at `mix.sampleRate` Hz starting at time `0`.

### 6.6 Phoneme Timing (`POST /synth/duration`)

If `group.durationMode="full"`, the client calls `POST /synth/duration` and merges each returned `output.notes[i].phonemes[j].start` into the corresponding input phoneme. Each `start` value is an offset in seconds relative to the owning note's start time and may be negative for consonant anticipation.

If `group.durationMode="skip"`, the server rejects duration prediction requests with HTTP `422` and does not fabricate timing. Clients supply phoneme `start` values directly to subsequent stages.

### 6.7 Parameter Preparation (`POST /synth/parameter`)

The client inspects `group.audioDependencies` and recursively traverses `dependsOn` in `group.parameterPipeline` to determine the dependency order.

- Parameters with `type="direct"` are client-supplied conditioning curves and cannot have a nonempty `retake` range.
- Parameters with `type="indirect"` can be predicted by including `retake`, or supplied as fixed conditioning curves by omitting `retake`.
- `retake` specifies a half-open frame range `[position, position + length)` on that parameter's input `sampleRate` grid, corresponding to `[position / sampleRate, (position + length) / sampleRate)` seconds within `pieceDuration`.
- A `retake` with `length = 0` performs no recomputation.
- When `retakeMode="full"`, every nonempty `retake` must cover the entire piece. When `retakeMode="range"`, subranges are also accepted. An unsupported subrange is rejected with HTTP `422` and is never silently expanded.
- The response returns predicted curves and their sampling rates in `output.parameters`. Clients retain these curves as inputs for dependent parameter predictions and audio rendering.

### 6.8 Audio Generation (`POST /synth/audio`)

The client supplies timed notes, `pieceDuration`, `mix`, and every parameter listed in `group.audioDependencies` (without `retake`). Omitting `values` or supplying an empty `values` array on an `AudioParameter` substitutes that parameter's `defaultValue`. Audio generation never implicitly predicts missing parameters.

Optional `outputAudio` preferences constrain the returned `output.audioUrl`.

### 6.9 Long Content and Segmentation

For long compositions, clients should split the score into independent segments at silent intervals between phrases without splitting sustained notes or slurs. Each segment should include a short leading margin before the first note for consonant anticipation and a short trailing margin after the last note for vocal decay.

Clients include both margins in `pieceDuration`, prepare all timings, mix weights, curves, and retake ranges in segment-local coordinates, and place the rendered audio back onto the global timeline using the segment's start offset without clipping audible onsets or tails.

## 7. Extraction Model and Workflow

1. **Discovery**: `GET /extractors` lists available extractors grouped under `note`, `tempo`, `pitch`, and `separation`. Individual metadata is retrieved via `GET /extractor/note?id=...`, `GET /extractor/tempo?id=...`, `GET /extractor/pitch?id=...`, and `GET /extractor/separation?id=...`.
2. **Input preparation**: Clients inspect `ExtractorInfo.inputAudio` and provide an `input.audioUrl` satisfying the extractor's accepted schemes, formats, sample rates, channel counts, and optional `maxDuration`.
3. **Execution and output coordinates**:
   - `POST /extract/note`: Returns `output.notes` using `NotePosition` (`gap` and `duration` in seconds) and integer `cent` in `[0, 12800]`.
   - `POST /extract/tempo`: Returns chronologically ordered `output.beats` with `position` (absolute seconds from audio start) and boolean `downbeat`.
   - `POST /extract/pitch`: Returns voiced `output.segments` sampled at `output.sampleRate` Hz. Each segment's `gap` is the count of unvoiced frames before the segment (measured from frame `0` for the first segment, or from the end of the previous segment for subsequent segments), and `pitch` holds values in MIDI cents (`[0, 12800]`).
   - `POST /extract/separation`: Accepts optional `outputAudio` preferences and returns `output.tracks` matching the order and stable `name` identifiers declared in `SeparationExtractorInfo.tracks`.

## 8. Security and Deployment Considerations

- **Authentication**: Servers deployed beyond trusted loopback interfaces should require standard HTTP authentication such as `Authorization: Bearer <token>`, returning `401` or `403` Problem Details on failure.
- **Rate Limiting and Capacity**: Multi-tenant servers should enforce request quotas and concurrency limits, returning `429` or `503` with `Retry-After` when capacity is exhausted.
- **Resource Limits**: Servers should enforce maximum request body sizes, audio durations, and decoding limits to prevent memory exhaustion.
- **External URL Fetching**: Servers that accept `http`/`https` input URLs must validate target addresses against private network ranges (SSRF protection), enforce transfer timeouts and byte limits, and avoid leaking internal network errors in problem details.
