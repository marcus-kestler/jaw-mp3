# jaw-mp3

A minimal command-line MP3 encoder built on [LAME](https://lame.sourceforge.io/).
It reads raw 32-bit float PCM and writes an MP3 file. That is all it does.

**Licence: LGPL-2.1-or-later.** See [LICENSE](LICENSE). This repository is the
complete corresponding source.

## Why it exists

LAME is LGPL-2.1. Section 6 of that licence requires that a proprietary program
linking it leave users able to substitute their own build of the library. Shipping
the library as a replaceable shared object is the usual way to satisfy that — and it
stops working inside a signed **MSIX** package or a Mac App Store bundle, where the
package's code-integrity catalogue covers every binary in it: a replaced DLL fails
validation and the application will not launch.

Moving the encoder into a separate program resolves that rather than papering over
it. A distinct executable communicating across a process boundary is not a "work
that uses the Library", so §6 never attaches to the calling application. This
program *is* LGPL, and its source is published here, which is all the licence asks
of it.

It was written for [JAW AI](https://jawaudio.ai), but there is nothing
application-specific in it.

## Usage

```
jaw-mp3 --in <raw.f32> --out <file.mp3> --rate <hz> --channels <1|2>
        --mode cbr|abr|vbr [--bitrate <kbps>] [--vbr-q <0..9>]
        [--stereo joint|stereo]

jaw-mp3 --version
```

| Flag | Meaning |
|---|---|
| `--in` | Raw **interleaved 32-bit float** samples, native byte order, no header. The frame count is derived from the file size. |
| `--out` | Destination `.mp3`. Overwritten if it exists. |
| `--rate` | Sample rate in Hz. No resampling is performed; this describes the input. |
| `--channels` | 1 or 2. |
| `--mode` | `cbr` (constant), `abr` (average) or `vbr` (variable). |
| `--bitrate` | kbps target for `cbr`/`abr`. Default 192. Clamped to 160 below 32 kHz, which is the MPEG-2 ceiling. |
| `--vbr-q` | 0 (best) .. 9 (smallest) for `vbr`. Default 2. |
| `--stereo` | `joint` (default) or `stereo`. Ignored for mono. |

Exit status is 0 on success. Any failure prints a single human-readable line to
**stderr** and exits non-zero, so a calling process can surface the message as-is.

There is no header format to get wrong because there is no header: the caller writes
the samples it already has in memory, and the geometry travels in the arguments.

## Building

Requires CMake ≥ 3.22, a C++17 compiler, and libmp3lame.

```bash
# macOS / Linux
brew install lame          # or: apt install libmp3lame-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

```powershell
# Windows — vcpkg.json declares libmp3lame, so the toolchain file installs it.
# Run from a Developer Command Prompt, or any shell with the MSVC toolchain on PATH.
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

If LAME lives somewhere the detection does not look, point at it directly:
`-DJAWMP3_LAME_LIBRARY=… -DJAWMP3_LAME_INCLUDE_DIR=…`. A parent CMake project that
has already resolved LAME passes those two variables down.

## Third-party

Links **LAME 3.100**, unmodified, © The LAME project and contributors, LGPL-2.1.
Source: <https://lame.sourceforge.io/>.
