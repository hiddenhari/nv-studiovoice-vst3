# NV Audio Effects ¡ª Windows x64, NVIDIA Maxine AFX 3.0
Use one multi-class bundle, afx3-release/VST3/Release/voice_live.vst3. Scan this folder's parent instead of the legacy build (the original Studio Voice class ID is retained). Do not move the worker or SDK: this local build embeds their absolute paths. Do not ship the SDK or models with the plug-in.

## Optional downloads
Run from the parent project in PowerShell. This machine already has the core and basic Studio Voice LL. On a fresh machine put the 3.0.0.51 core archive listed in SDK-downloads.csv under downloads/ and run .\afx3\prepare-afx.ps1 -CoreOnly. Keep the sibling external/vst3sdk checkout. For NVIDIA's downloader set NGC_CLI_API_KEY privately in the PowerShell session. Accept NVIDIA's applicable terms and request Speaker Focus access if needed.

    .\afx3\prepare-afx.ps1 -Architecture blackwell -Effects denoiser,dereverb,dereverb_denoiser
    .\afx3\prepare-afx.ps1 -Architecture blackwell -Effects studio_voice_low_latency
    .\afx3\prepare-afx.ps1 -Architecture blackwell -Effects speaker_focus
    .\afx3\prepare-afx.ps1 -List
    .\afx3-release\bin\voice_probe.exe external/afx --effect 2

Each download is independent of the build. The SDK script fetches the 3.0.0 library and matching 48 kHz model packages, headers and license. Use the same architecture each time (blackwell default, ada, ampere or turing). Manual installs follow external/afx/features/README.md. -List checks files only; --effect SLOT actually loads and processes ten silent frames. Reinsert after installing a model.

## Use
Choose an entry in the host's effect browser. The host must support multiple VST3 classes per bundle. Each instance runs one effect; stack instances for serial processing. Each adds its own GPU load and 100 ms of reported buffering when active. Use the combined model instead of two instances for echo + noise. Only real-time 48 kHz mono is processed. Stereo, offline setup, missing assets or initialization failure pass through dry. Bypass retains active buffering. Expect additional unmeasured model delay for effects other than Studio Voice; their tags currently assume zero lookahead. Test timing before parallel mixing.

Slots: 0 Studio Voice LL; 1/2 Noise Removal v1/v2; 3 Room Echo Removal; 4 combined; 5 Speaker Focus (early access); 6¨C11 Studio Voice Bright, Vibrant, Flat, Full, Thin, Warm (require companion profile package). Studio Voice HQ is offline/chunk-based and Super Resolution changes rates, so neither fits this insert. See https://docs.nvidia.com/maxine/afx/latest/ .

The editor's bypass, comparison recording and preview require an in-process controller. Use headphones; preview goes to the Windows default playback device. Save WAV writes original and processed channels. The dry voice_vst3 is a separate test target.

## Build from the parent in x64 VS Developer PowerShell
    cmake -S afx3 -B afx3-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DVOICE_BUILD_PROBE=ON -DVOICE_BUILD_LIVE=ON
    cmake --build afx3-release
    ctest --test-dir afx3-release --output-on-failure
    .\afx3-release\bin\live_host.exe .\afx3-release\VST3\Release\voice_live.vst3\Contents\x86_64-win\voice_live.vst3 --scan

Replace --scan with input.f32 output.f32 SLOT for a real-time host test using raw mono 48 kHz float32. The scan verifies IDs and creation, not GPU quality. Only slot 0 had assets at initial verification.
