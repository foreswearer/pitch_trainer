# Pitch Trainer

An ear, voice and instrument trainer for Windows and Android, written in [Blood](https://github.com/anomalyco/blood).

**Match.** The app plays a note. Sing or play it back, in any octave, and hold it in tune for a second. The ring fills while you are on the note, and the trace shows how far the centre of your note is off, in cents; vibrato averages out. Choose ±50, ±25 or ±10 cents.

**Intervals.** The app plays two rising notes. Name the interval, from a choice of 4, 8 or 12.

It follows one note at a time, from E1 to C7, not chords. Audio is analysed on the device and never stored or sent. Scores last until you close the app. Use headphones if your speaker is loud.

## Get it

Each push builds both apps. Open the latest [Build run](../../actions/workflows/build.yml) and download `PitchTrainer-windows` or `pitch-trainer-android`. Pushing a `v*` tag runs the same build.

- Windows 10/11, x86-64. The exe is not code-signed, so SmartScreen warns on first run.
- Android 9 or newer, arm64, with Vulkan 1.1.

CI signs the APK with a new debug key each time, so uninstall the old version before installing a new one. To sign with your own key, add the repository secrets `ANDROID_KEYSTORE_B64` and `ANDROID_KEYSTORE_PASSWORD`.

## Build it

Install Blood 0.0.30, then:

```sh
./scripts/vendor.sh     # once: fetches Blood's Android host
blood test              # no device needed
./scripts/android.sh    # build/pitch-trainer.apk; needs JDK 17+ and ANDROID_HOME with the NDK
```

```powershell
./scripts/windows.ps1   # build\PitchTrainer.exe; needs LLVM and the Visual Studio C++ build tools
```

## Where things are

| Folder | Contents |
|---|---|
| `core` | Notes, tones, pitch tracking and both exercises, with no device access |
| `view` | The screen, shared by both apps |
| `host` | The microphone and speaker: WASAPI and waveOut on Windows, AAudio on Android |
| `desktop` | The Windows window and loop |
| `android` | The Android library and activity |
| `scripts` | Builds, and the smoke tests CI runs on a Windows machine and an Android emulator |
