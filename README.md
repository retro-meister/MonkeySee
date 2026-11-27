# MonkeySee

MonkeySee is a replay analyser for *Super Monkey Ball* and *Super Monkey Ball 2*. The games' replay files do not store the input data, but MonkeySee is able to recover the exact original inputs by implementing a lightweight simulation of the physics and reconstructing the inputs frame-by-frame. It works very quickly so hundreds of replays from a memory card can be scanned within seconds. The inputs can be replayed back in an interactive 3D viewer (desktop and web) or in Dolphin. MonkeySee also includes a CLI.

MonkeySee can calculate a JIT (jitter) score from 0-1 for each replay, which is a general heuristic of how jittery/unnatural the movements are. High values close to 1 indicate rapid-pausing (the most common cheating method in replays).

View the website version here: <https://monkeysee.pages.dev/>

![MonkeySee](media/screenshot.png)

https://github.com/user-attachments/assets/1bddc6b9-cac4-4460-bbd7-efb0e7631c76

## Requirements

- GameCube disc images (`.iso` / `.gcm`) for *Super Monkey Ball* and/or *Super Monkey Ball 2*.
- C11 compiler and CMake to build from source.
- `ffmpeg` on `PATH` (or alongside the binary) for video export.
- Custom headless Dolphin (included here as a submodule) for video export.

## Usage

Run `monkeysee` with no arguments to open the viewer, then drop disc images and memory cards onto the window.

```sh
# List replays on a memory card, .gci file, or folder
monkeysee list <card>

# Open the viewer directly to a replay
monkeysee play <iso> <card> [replay]

# Verify a replay frame by frame
monkeysee verify <iso> <card> <replay>

# Export recovered inputs as CSV to stdout
monkeysee recover <iso> <card> <replay> > inputs.csv

# Export a video (sources: dolphin, sim, inputs)
monkeysee video [--stacked] [--source dolphin|sim|inputs] <iso> <card> <replay> <out.mp4>

# Batch-export all replays (optionally combined into one file)
monkeysee videos [--stacked] [--combine] [--source dolphin|sim|inputs] <iso> <card>... <out-dir|out.mp4>
```

`<replay>` accepts a list index, unique stage label (e.g. `E09`), or internal save name. `<iso>` may be a single disc image or a directory containing SMB1 and/or SMB2 discs. Run `monkeysee help` for all commands.

## Building

### Native (macOS, Windows, Linux)

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

- Pass `-DMONKEYSEE_VIEWER=OFF` for a headless CLI-only build.
- On Linux, X11 and OpenGL development headers are required for the viewer.

### Bundled Headless Dolphin (optional)

```sh
git submodule update --init --recursive third_party/dolphin
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMONKEYSEE_DOLPHIN=ON
cmake --build build --target dolphin
```

### Web (Emscripten)

```sh
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web --target monkeysee
```

To serve locally on port 8000:

```sh
cmake --build build-web --target serve
```
