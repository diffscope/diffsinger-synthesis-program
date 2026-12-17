# DiffSinger Synthesis Program (DSSP) Implementation Notes

## 1. Relationship to the DSSP API

Two distinct concepts share the `DSSP` abbreviation:

- **DiffScope Synthesis Platform API (DSSP API)**: An open, implementation-independent HTTP protocol for singing voice synthesis and audio analysis, specified by [DSSP API v1.0 Specification](api/protocol.md) and [openapi.json](api/openapi.json). The DSSP API is neither specific to DiffSinger Synthesis Program nor restricted to the DiffSinger synthesis engine.
- **DiffSinger Synthesis Program (DSSP)**: A C++23 server executable that implements the DiffScope Synthesis Platform API and provides the `diffsinger` synthesis architecture defined in [DiffSinger Architecture Contract](architectures/diffsinger.md) alongside audio extraction services.

Every default, media constraint, identifier format, streaming progress rule, and environment tag detail in this document applies solely to DiffSinger Synthesis Program. Other servers implementing the DSSP API may support different synthesis architectures, URI schemes, audio encodings, resampling behavior, or deployment policies.

## 2. Service Endpoints and Defaults

- **Default address**: `127.0.0.1:13711`, configurable via `--host` / `--port` or `DSSP_HOST` / `DSSP_PORT`.
- **API catalog**: `GET /.well-known/api-catalog` (RFC 9727 linkset advertising `/v1`, `service-desc` at `/v1/x-docs/api/openapi.json`, and `service-doc` at `/v1/x-docs/implementation.md`).
- **Embedded documentation endpoints**:
  - `GET /v1/x-docs/implementation.md` (`text/markdown; charset=utf-8`): Serves this document.
  - `GET /v1/x-docs/api/openapi.json` (`application/json`): Serves [openapi.json](api/openapi.json).
  - `GET /v1/x-docs/api/protocol.md` (`text/markdown; charset=utf-8`): Serves [DSSP API v1.0 Specification](api/protocol.md).
  - `GET /v1/x-docs/architectures/diffsinger.md` (`text/markdown; charset=utf-8`): Serves [DiffSinger Architecture Contract](architectures/diffsinger.md).
- **Service information (`GET /v1/info`)**:
  - `apiVersion`: `{"major": 1, "minor": 0}`.
  - `capabilities`: `synthesis = true`, `extraction = true`, `streaming = true`, and `media = {"inputSchemes": ["data"], "outputSchemes": ["data"], "maxPayloadBytes": <configured-max-request-body-size>}`.
  - `server`: `{"name": "DiffSinger Synthesis Program", "version": "<program-version>"}`.
- **Supported synthesis architectures**: `diffsinger` (see [DiffSinger Architecture Contract](architectures/diffsinger.md)).

## 3. Package Discovery and Resource Identifiers

DSSP discovers singers, language converters, and extractors from SynthRT packages installed via `dspm` in `--package-dir`.

- Singer and extractor identifiers use the SynthRT resource reference format `<package-id>=<version>:<category>/<contribution-id>` (for example `example/singers=1.0:singer/main`).
- Identifiers contain `/` and `:` characters and are transmitted in query parameters or JSON request bodies as defined by the DSSP API specification.
- DSSP acquires a shared `dspm` store lock on `<package-dir>/.dspm/lock` for the lifetime of the server process.

## 4. Media Representation and Audio Constraints

DSSP does not perform sample-rate conversion (SRC) or format transcoding.

### 4.1 URI Schemes

- Only the `data` URI scheme (RFC 2397) with canonical base64 encoding is supported for both input and output resources.
- Any download request whose `acceptableSchemes` excludes `data` fails with HTTP `422` (`urn:dssp:error:unsupported-output-media`).
- Any extraction input whose `audioUrl` does not use `data` fails with HTTP `422` (`urn:dssp:error:unsupported-input-media`).

### 4.2 Singer Static Media

- `GET /v1/singer/avatar`, `GET /v1/singer/background`, and `GET /v1/singer/demo-audio` read the localized files declared by the singer package and detect their MIME types from file contents using `libmagic`.
- If a singer declares no avatar or background image, `avatarUrl` or `backgroundUrl` is returned as `null`.
- If a file's detected MIME type (or, for `demo-audio`, its sample rate or channel count) does not satisfy the client's query preferences, the server returns HTTP `422` (`urn:dssp:error:unsupported-output-media`). Sample rate and channel count inspection for `demo-audio` supports RIFF WAV files. Non-WAV demo files are accepted when `acceptableSampleRates` and `acceptableChannelCounts` are omitted or empty, and are rejected with HTTP `422` (`urn:dssp:error:unsupported-output-media`) when either constraint is nonempty.

### 4.3 Synthesized and Separated Audio Output

- `POST /v1/synth/audio` encodes mono (`1` channel) 32-bit IEEE float RIFF WAV (`audio/wav; codecs=3`) at the selected vocoder's native sample rate. `GroupMetadata.outputAudio` advertises this native format, sample rate, channel count, and the `data` scheme.
- `POST /v1/extract/separation` encodes each separated track as 32-bit IEEE float RIFF WAV (`audio/wav; codecs=3`) at the extractor's native sample rate and channel count. `SeparationExtractorInfo.outputAudio` advertises these exact output capabilities.
- Output preferences that exclude `data`, `audio/wav; codecs=3` (for example requiring `audio/flac` or `audio/wav; codecs=1`), the native sample rate, or the native channel count are rejected with HTTP `422` (`urn:dssp:error:unsupported-output-media`).
- A bare `audio/wav`, `audio/*`, or `*/*` preference matches the server's `audio/wav; codecs=3` output.
- Float32 RIFF WAV output is bounded by the 32-bit RIFF container size limit. Pieces or separation inputs exceeding this limit are rejected with HTTP `422` (`urn:dssp:error:limit-exceeded`).

### 4.4 Extraction Input Audio

- Extraction inputs (`POST /v1/extract/*`) require a canonical base64 `data` URL with MIME type `audio/wav` or `audio/x-wav`.
- Supported WAV encodings are RIFF PCM (8, 16, 24, or 32 bit) and IEEE float (32 or 64 bit) with finite samples.
- Input audio must match the extractor's exact native sample rate (`ExtractorInfo.inputAudio.acceptableSampleRates = [<native-sample-rate>]`).
- Note, tempo, and pitch extractors accept any positive channel count and average multichannel audio to mono (`preferredChannelCount = 1`, `acceptableChannelCounts` omitted).
- Separation extractors require the exact channel count declared by the separation model (`preferredChannelCount = <channels>`, `acceptableChannelCounts = [<channels>]`).
- Input audio violating any of these media constraints fails with HTTP `422` (`urn:dssp:error:unsupported-input-media`).

## 5. Streaming Heartbeats and Task Progress

- **Heartbeat interval**: Repeating `queue` and `progress` keepalive events are sent every `10` seconds by default. Configure a positive integer interval in seconds with `--stream-heartbeat-interval <seconds>` or `DSSP_STREAM_HEARTBEAT_INTERVAL`.
- **Queue events**: Only the initial inference pool admission emits `queue` events. Subsequent internal resource waits retain the last `progress` state.
- **Progress scope**: `progress.value` measures model inference work from `0` to `1` and excludes request decoding, input audio decoding, audio slicing, and output WAV encoding.
  - `POST /v1/synth/parameter`: When both pitch and variance stages execute, pitch completion advances progress to `0.5` and variance completion advances progress to `1`. When only one stage executes, completion advances progress to `1`.
  - `POST /v1/synth/audio`: Covers acoustic and vocoder inference. Silent pieces return a terminal `result` event directly without emitting `queue` or `progress`.
  - `POST /v1/extract/note` and `POST /v1/extract/pitch`: Progress is weighted across automatically sliced audio spans by frame count.
  - `POST /v1/extract/tempo` and `POST /v1/extract/separation`: Progress reflects updates reported by the underlying inference executive.
- **Terminal errors after `progress = 1`**: Reaching `1` indicates completion of model inference. Post-inference validation or WAV encoding failures still emit a terminal `error` event.

## 6. Environment Tag Computation

`POST /v1/synth/env-tag` returns a tag formatted as `ds1.<sha256>`. The digest covers:

- The internal DiffSinger synthesis contract identifier.
- The DSSP program version and linked SynthRT and Wolf revisions.
- Effective `steps` and `depth` options from `context.archExtra`.
- Ordered singer sources, resolved logical speakers, and per-stage speaker mappings.
- SHA-512 content hashes recorded by `dspm` for every referenced package and active imported dependency.

Replacing a package in the `dspm` store changes the computed `envTag` after DSSP restarts.

## 7. Error Reporting, Deployment, and Security Scope

DSSP defines no custom error types beyond the [DSSP API v1.0 Specification](api/protocol.md). Standard HTTP transport errors and internal `500` responses (including NDJSON `error` events) use `type = "about:blank"`, while internal diagnostic categories remain confined to stderr logs.

DSSP is designed for local or trusted-network execution and does not provide built-in authentication, TLS termination, or rate limiting. When exposing DSSP beyond loopback, deploy it behind a reverse proxy configured with TLS, authentication, request size limits, rate limits, and disabled response buffering for `application/x-ndjson`.
