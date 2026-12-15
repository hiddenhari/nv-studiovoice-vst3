> **Multi-effect branch:** See [AFX 3.0 setup and build instructions](afx3/README.md). The original Studio Voice project is preserved below and on main.

# NV Studio Voice VST3

**Status: experimental GPU VST3 alongside the default dry prototype.** Native Windows editor on voice_live. No standalone app.

### Record and compare

Use voice_live in a Windows VST3 host with 48 kHz mono real-time processing and the processor/controller in the same process. Open its editor. The top switch automates host bypass. Wait for Engine active, then:

1. Record replaces the previous take. Up to 15 seconds are held in RAM, never saved to project state. Capture skips the initial 100 ms delay to exclude pre-click audio. Leave a brief pause after speaking before pressing Stop.
2. Play previews only on the Windows default playback device. Use headphones and check the default device isn't a virtual cable feeding chat. Preview is not mixed into the VST bus. Switch Original / Enhanced during playback, click the waveform to seek, or pause and resume.
3. Stop rewinds. Clear discards the take. The editor stops preview and recording when closed. Reopening it on the same instance retains the last take until replaced or cleared. A warning marks clips containing dry fallback or bypass.

The recorder takes both sides at the same point of the delay line, not the undelayed input versus a late result. It never opens a capture device. If the UI says Controller disconnected, check that the host connects VST3 message peers without process bridging.

### Local Windows GPU build

After preparing the SDK as below, run from an x64 Visual Studio environment:

    cmake -S . -B build-release -DVOICE_BUILD_PROBE=ON -DVOICE_BUILD_LIVE=ON
    cmake --build build-release
    ctest --test-dir build-release --output-on-failure

The additional voice_live.vst3 has separate class IDs. It references this build's voice_probe.exe and SDK by absolute path. Do not redistribute it. Real-time mono 48 kHz setup waits for worker warmup (up to about 10 s); unsupported setups or failed startup remain zero-delay dry. For file testing supply six seconds of raw mono 48 kHz float32 little-endian audio, not a WAV header:

    build-release/bin/live_host.exe build-release/VST3/Release/voice_live.vst3/Contents/x86_64-win/voice_live.vst3 input.f32 output.f32

The host test feeds 128-sample blocks and flushes the declared delay. The plug-in reports 4800 samples at successful setup. For original frame i, SDK reply i+7 is due at i+10. Two four-slot shared-memory queues carry generation/index-tagged frames. Missing replies select the corresponding delayed original, not the current microphone. Bypass keeps the delay; the worker continues processing. Recovery fades in over 96 samples. After an exit or a stalled request queue (750 ms without consumption), a supervisor retires the old process and starts a new one. It keeps the original delay and mapping, pauses submissions during warmup and retries with 250 ms to 4 s backoff.

Recovery checks (no microphone):

    build-release/bin/recovery_test.exe
    build-release/bin/gpu_recovery_test.exe build-release/live/in.f32

The first test simulates two exits, a hang and shutdown during retry. The second needs six seconds of 48 kHz mono raw float32 speech. It requests exit of its own GPU worker after one second, checks exact delayed dry samples when frames are unavailable, and verifies enhancement returns. Recovery time includes SDK reload; the host should keep playing original audio throughout. Use a matched plugin and worker build. The default voice_vst3 remains unchanged in behavior.

## Build and test

Use x64 Visual Studio Developer PowerShell with C++20, CMake and Ninja. Skip the clone if already present.

```powershell
git clone --depth 1 -b v3.8.0_build_66 --recursive --shallow-submodules https://github.com/steinbergmedia/vst3sdk.git external/vst3sdk
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
ctest --test-dir build-release --output-on-failure
```

Tests run Steinberg validation and dry delay checks. The bundle is under `build-release/VST3/Release`; nothing is installed automatically.

## Optional GPU smoke test

Keep the completed NVIDIA downloads in `downloads/` alongside the project’s local inventory (`SDK-downloads.csv` at project root). The feature DLL is required, not just its checksum. Use PowerShell 7:

```powershell
./prepare-afx.ps1
cmake -S . -B build-release -DVOICE_BUILD_PROBE=ON
cmake --build build-release --target voice_probe
./build-release/bin/voice_probe.exe external/afx
```

Use `-HeadersOnly` on the preparation script for a compile-only check. The default probe checks ten silent frames. For a paced file test use Python 3.10+ on Windows with a 1-60 second 48 kHz mono PCM16 WAV and a new output directory:

    python src/speech.py speech.wav build-release/listening-test
    python -B tests/speech_test.py

Open compare.html locally to switch between aligned input and enhanced speech at the same playhead. It embeds both recordings; treat the entire folder as private. No microphone access. The folder also contains input.wav, output.wav and unaligned raw.wav with a half-second flush. Alignment uses RMS-envelope correlation at 1 ms resolution, not sample-accurate phase matching.

The diagnostic --worker mode warms up, emits VOICE1 followed by LF and reads 480 little-endian float32 samples per request. Each reply is float64 Run milliseconds followed by 480 float32 samples. Blocking pipes are for the probe only. Keep them off the audio callback.

Two excerpts of the [Harvard sentences](https://github.com/realpython/python-speech-recognition/blob/master/audio_files/harvard.wav) gave a 70 ms speech offset. Start testing a 100 ms budget (70 ms model + 10 ms collection + 20 ms scheduling/processing), not a measured host delay. Stress-test before declaring latency. Next: bounded nonblocking worker transport, frame adaptation, timed dry fallback and host integration. For the editor, explicitly record a short pair of aligned host input/output streams in memory and use a single replay cursor. No hardware capture or automatic replay to a live chat bus.

## Goal

Run NVIDIA Studio Voice Low Latency as a standalone app or a VST3 plugin. Success means natural speech, acceptable conversational delay, and a working microphone even if the AI engine fails.

**First milestone:** run NVIDIA's 48 kHz Studio Voice Low Latency sample with a separately licensed Windows x64 SDK and matching model. Measure speech delay before building the UI. A working installation of NVIDIA Broadcast is not an SDK installation.

## Runtime and licensing decision

Research snapshot: 2026-12-15. The first target is Windows 11 x64, GeForce RTX 5070 Ti (Blackwell), driver 617.14. This exceeds the [documented x64 driver minimum](https://docs.nvidia.com/maxine/afx/latest/WindowsAFXSDK/GetStartedOnWindows.html) of 572.61. Actual effect support still needs a load-and-run test.

| Source | What was verified | Project decision |
| --- | --- | --- |
| Installed NVIDIA Broadcast 2.3.0 | Its versioned `ProgramData\NVIDIA\NGX\models\nvbcast` cache contains NVIDIA-signed `NVAudioEffects.dll` (3.0.0.44) and `nvafxstudiovoicelowlatency.dll`. | Do not load, copy, redistribute or depend on the cache. The installed Broadcast license treats the application as a single product. |
| [Public Audio Effects redistributables](https://www.nvidia.com/en-us/geforce/broadcasting/broadcast-sdk/resources/) | The [RTX 50 x64 1.6.1.2](https://international.download.nvidia.com/Windows/broadcast/sdk/AFX/2025-01-21_NVIDIA_AFX_SDK_Win_v1.6.1.2-GA_Blackwell.exe) and [RTX Spark ARM64 3.0.0.50](https://international.download.nvidia.com/Windows/broadcast/sdk/AFX/2026-08-14_NVIDIA_AFX_SDK_Win_v3.0.0.50_Blackwell_ARM64.exe) installer file lists both include the core DLL. Neither lists the Studio Voice feature DLL or model. | Neither package supplies the required x64 Studio Voice stack. The ARM64 package is also the wrong CPU architecture. |
| [Windows AFX SDK on NGC](https://catalog.ngc.nvidia.com/orgs/nvidia/maxine/resources/maxine_windows_audio_effects_sdk) and [feature collection](https://catalog.ngc.nvidia.com/orgs/nvidia/teams/maxine/collections/maxine_windows_audio_effects_sdk_collection) | NVIDIA documents a core package plus a separate feature library and GPU-specific model. The guest catalog requires access through the Developer Program or AI Enterprise. | Obtain the **x64** release and `studio_voice_low_latency-48k` through NVIDIA. Confirm the exact versions and terms after sign-in. No anonymous standalone download of the feature DLL was verified. |
| [NVIDIA Windows 3.0.0 sample code](https://github.com/NVIDIA-Maxine/AFX-SDK-Samples/tree/3.0.0/windows) | [MIT license](https://github.com/NVIDIA-Maxine/AFX-SDK-Samples/blob/3.0.0/windows/LICENSE) for the covered source. | Retain copyright and license notices when reusing code. This does not license the SDK binaries or weights. |

### What the licenses allow

- **Broadcast:** `C:\Program Files\NVIDIA Corporation\NVIDIA Broadcast\EULA.txt` (January 13, 2025), §§1, 2.3–2.4, 2.7 and 6. The personal license permits use with NVIDIA GPUs, prohibits redistribution and separate component use, and restricts development of competing products. No separate grant for these two DLLs was found in the accompanying notices. Loading them in place would still use them separately.
- **SDK:** The public x64 1.6.1.2 installer contains the June 2024 NVIDIA Software License Agreement and AI Product-Specific Terms. Its conditional distribution grant for compatible applications does not establish rights to a later NGC feature. Likewise, the [2021 Maxine SDK agreement](https://developer.download.nvidia.com/licenses/Maxine_SDK_License_1Apr2021_updated.pdf) applies to materials supplied under that agreement.
- **Current NGC route:** Check the exact package and order against the [NVIDIA Software License Agreement](https://www.nvidia.com/en-us/agreements/enterprise-software/nvidia-software-license-agreement/) and [AI Product Terms](https://www.nvidia.com/en-us/agreements/enterprise-software/product-specific-terms-for-ai-products/). Under §F, a Developer Program personal license for Enterprise software covers internal, non-production evaluation, development and testing only. It does not permit including that software in a customer product. A trial is also limited (§B.2). Under §§B.1, B.3 and D, a qualifying license can allow distribution as part of a value-added product, subject to its order, fees, NVIDIA platform restrictions, end-user protections, notices and usage reporting. Confirm which grant applies before release.
- **Models:** Check the Studio Voice model and optional profile model separately. If supplied under the [NVIDIA Community Model License](https://www.nvidia.com/en-us/agreements/enterprise-software/nvidia-community-models-license/), §1.2 has a production exception for specifically designated RTX models used on qualifying local PCs. Owning an RTX GPU alone does not establish that designation or license the DLLs.

**Release decision:** Keep proprietary packages, headers, weights and credentials out of source control and public builds. Ask NVIDIA to confirm the terms for the exact x64 core, feature and models, including whether a standalone app and VST3 may use a user-installed runtime, whether bundling is allowed, and whether each end user needs a license. Check branding, competition restrictions and permission to publish benchmarks. A free plugin or separate download does not turn a development license into production rights.

## First release scope

- One live microphone stream, 48 kHz mono float internally. Start with the uncolored Studio Voice output. NVIDIA's profile **Passthrough** still enhances speech; **Bypass** outputs the original microphone.
- Standalone: select a WASAPI capture device and render destination. For voice chat, send audio to the playback side of a user-installed virtual cable and select its recording side in the chat app. Headphone monitoring is opt-in. No virtual microphone driver in v1.
- VST3: accept audio from the host, with mono and dual-mono microphone layouts. Do not open hardware devices. Start with 48 kHz; pass unsupported rates, true stereo material outside the selected mic mode and offline renders through unchanged with a clear status.
- Shared controls: enable/bypass, input and output meters, current profile if available, engine status, delay, missed frames and retry. Defer offline High Quality, effect chains, arbitrary resampling and additional GPU families until the base path passes.

## Proposed architecture

Use C++20, CMake, MSVC x64, native WASAPI and the [MIT-licensed Steinberg VST3 SDK](https://github.com/steinbergmedia/vst3sdk/blob/master/LICENSE.txt). Build the audio path without NVIDIA dependencies by default. Only the optional worker needs AFX headers and runtime access.

```text
Input ─┬─► dry delay line ───────────────────────────────────┐
       │                                                     ▼
       └─► frame adapter ─► input queue ─► AFX worker    select/mix ─► output
                                               │             ▲
                                               └─► results ──┘
```

| Target | Responsibility |
| --- | --- |
| `voice_core` | Adapt arbitrary host blocks to SDK frames, keep an independent dry delay line, align results by stream generation and sample index, crossfade and count misses. |
| `voice_worker` | Separate process owning the NVIDIA runtime, GPU state, effect handle and model. Communicate through preallocated shared-memory audio queues and a separate control channel. A hung or crashed worker must not take the host or dry path down. |
| `voice_probe` | Reproduce configuration, run a paced test recording, report frame sizes, processing time, measured speech offset and error details without a DAW. |
| `voice_app` / `voice_vst3` | Own device or host integration, user settings, meters and worker supervision. Keep machine-specific SDK paths out of DAW project state. |

**Timing contract:** Measure the model's speech offset separately from frame collection and worker scheduling. Choose one fixed delay in samples per active configuration that covers all three. Tag wet output with the original audio time it represents; delay the dry signal by the same total. Report that delay to the VST3 host. Verify alignment with recordings rather than inferring latency from `NvAFX_Run` execution time.

**Failure contract:** If unavailable at activation, start in zero-delay dry mode. If already active, preserve the declared latency through bypass, overload and recovery. Use the corresponding dry samples on the first missed deadline, discard stale results and never grow the queue to catch up. Use a short transition where both signals are available. Restart off the audio thread, clear old generations, warm up and resume only with aligned output. A change from zero to nonzero latency requires host notification and a safe reconfiguration point.

## Implementation milestones

### 1. Prove the licensed effect works

1. Obtain the [Windows SDK](https://docs.nvidia.com/maxine/afx/latest/WindowsAFXSDK/InstallTheAFXSDK.html), matching feature and [samples](https://github.com/NVIDIA-Maxine/AFX-SDK-Samples/tree/3.0.0/windows). Record package IDs, hashes, terms and access type. Use the documented 3.0.0 line as a candidate, not a promise of availability. Avoid `_woa` builds.
2. With `AFX_SDK_ROOT` pointing to the extracted x64 package and NGC authentication configured locally, check the available versions before downloading. Example for this GPU, from the SDK's `features` directory:

   ```powershell
   .\download_features.ps1 -list_versions -Effects studio_voice_low_latency-48k -NGC_Org nvidia -NGC_Team maxine
   .\download_features.ps1 -GPU_Architecture blackwell -Effects studio_voice_low_latency-48k -Version 3.0.0 -NGC_Org nvidia -NGC_Team maxine -Output_Directory .
   ```

3. Preserve the complete directory layout and downloader manifest. [Build the demo](https://docs.nvidia.com/maxine/afx/latest/WindowsAFXSDK/BuildTheSampleApplication.html) and run `.\run_effects_demo.bat -e studio_voice_low_latency -isr 48k -osr 48k` from its built `scripts` directory. Verify it also runs without network access after setup.

**Exit:** Listen to a valid enhanced WAV and identify the loaded core, feature and model from the SDK root. If access or terms block evaluation, work on the dry path and simulated worker only.

### 2. Measure the engine before designing the UI

- Load the core by absolute path in the worker with a restricted dependency search path. Never change the DAW's process-wide DLL search path. Use the [documented feature layout](https://docs.nvidia.com/maxine/afx/latest/UseAFXInApps/CreateAudioEffect.html) and matching headers. Reject wrong architectures, mixed versions, missing models and unsupported devices with actionable errors.
- Create `NVAFX_EFFECT_STUDIO_VOICE_LOW_LATENCY`, configure the model and 48 kHz stream, load it, and query actual input/output frame sizes, rates and channel counts. Run one continuous stream per handle; check every status and destroy the handle on teardown. Do not assume a 10 ms frame.
- Feed authorized speech recordings at wall-clock speed. Log cold start separately from warm p50/p95/p99 processing time, missed deadlines and speech delay. Compare quiet speech, plosives, sibilants, room echo, fan noise and silence at matched loudness. Measure delay with speech envelopes and marked phrase onsets; enhancement may suppress test clicks.

**Exit:** Choose a fixed latency budget from measurements. NVIDIA [warns of up to 110 ms extra latency](https://docs.nvidia.com/maxine/afx/latest/AboutTheEffects/AboutStudioVoiceEffect.html) and possible failure to keep up. If naturalness or conversational delay is unacceptable, revisit the target before investing in both front ends.

### 3. Build and break the shared live path

- Implement the dry path and a controllable worker that can delay, drop, reorder, corrupt or stop producing frames. Then attach the real worker. Keep allocation, locks, logging, waits, process control and NVIDIA calls off the callback.
- Test block sizes 32–1024, alternating sizes and partial frames. Simulate missing files, failed load, non-finite output, GPU contention, worker termination, restart and stream reset. Keep separate queues and state per instance.

**Exit:** A delayed identity worker reproduces the input sample-for-sample. Injected failures produce the correctly timed dry signal, with no callback stalls, replayed speech, unbounded delay or host crashes.

### 4. Deliver the standalone path

- Add event-driven WASAPI capture/render, device selectors, start/stop, meters, bypass and retry. Handle device clock drift with a bounded buffer and small rate corrections. Detect device removal and prompt for reconnection; do not silently switch to another microphone.
- Demonstrate `physical mic → app → virtual cable → voice chat`. Test with headphones and check for feedback, duplicate processing and drift.

**Exit:** Complete a 30-minute call, including a worker kill and restart, without losing the physical mic signal while the audio devices remain connected.

### 5. Deliver VST3 and optional profiles

- Implement stable plugin/parameter IDs, state versioning, latency reporting, automation and transport resets. Scanning and opening the editor must work without a GPU, SDK or worker launch. Handle multiple instances and suspend/resume.
- Add [microphone profiles](https://docs.nvidia.com/maxine/afx/latest/UseAFXInApps/SetParametersOfAnEffect.html) only if licensed and installed. Set the companion model path before load and profile ID after load. Missing profiles must leave basic enhancement usable.

**Exit:** Pass Steinberg's validator, test a live chain in MicVST and a DAW with delay compensation, verify saved sessions, and repeat the worker failure tests inside both hosts.

### 6. Release checks

| Requirement | Proposed acceptance test |
| --- | --- |
| Natural speech | Blind, level-matched dry/wet comparison with at least three speakers. Reject systematic word loss, clipped first syllables, robotic consonants or identity changes. |
| Conversational delay | Target ≤150 ms p95 from local mic input to receiving app, excluding network time. Measure the complete loopback path and the dry baseline. Confirm with a two-person call. This is a project target, not an NVIDIA guarantee. |
| Stable processing | Warm p99 worker time below the queried frame period and no missed frames over 30 minutes at nominal load. Repeat with GPU load and verify timely dry fallback under overload. |
| Deployment | Test a clean Windows x64 machine with and without the approved runtime. Verify install, runtime diagnostics, update and uninstall without touching Broadcast or another application's files. |

Package the signed app, worker and VST3 bundle only after confirming release rights. Include required notices and setup instructions. Keep listening fixtures and benchmark results private unless cleared for publication. Start capture only on request; do not save live microphone audio by default.

## References

- [NVIDIA Studio Voice: modes, profiles and latency](https://docs.nvidia.com/maxine/afx/latest/AboutTheEffects/AboutStudioVoiceEffect.html)
- [NVIDIA Audio Effects SDK for Windows](https://docs.nvidia.com/maxine/afx/latest/WindowsAFXSDK/GetStartedOnWindows.html)
- [NVIDIA Broadcast release notes](https://www.nvidia.com/en-us/geforce/broadcasting/broadcast-app/release-notes/)
- [MicVST host](https://github.com/philipz794/MicVST)
- [Echoless](https://github.com/Haor/Echoless)
- [Existing Maxine VST3 wrapper](https://github.com/RinLogs/nv-maxine-vst3) — reference for noise removal and dereverberation, not a Studio Voice implementation.
- [Snaptune](https://github.com/NicoFerni/snaptune) - reference standalone app plus vst3 plugin
