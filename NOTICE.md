# NOTICE

bespoke-aura is distributed under the GNU General Public License v3.0 (see [LICENSE](LICENSE)).

It is a derivative of and links against the following software. Their license files are kept in the
`external/BespokeSynth` submodule (and its own submodules) at the paths shown.

| Component | License | Location |
| --- | --- | --- |
| Bespoke Synth (Ryan Challinor and contributors) | GPL-3.0-or-later | `external/BespokeSynth/LICENSE` |
| JUCE 7 (Raw Material Software) | GPL-3.0 option of the JUCE 7 license; juce_core / juce_events / juce_audio_basics / juce_audio_devices are ISC | `external/BespokeSynth/libs/JUCE/LICENSE.md` |
| Ableton Link | GPL-2.0-or-later | `external/BespokeSynth/libs/ableton-link/LICENSE.md` |
| NanoVG | zlib | `external/BespokeSynth/libs/nanovg/LICENSE.txt` |
| Other libraries under `external/BespokeSynth/libs/` | see each directory | `external/BespokeSynth/libs/*` |
| Khronos OpenXR headers and loader (`org.khronos.openxr:openxr_loader_for_android` 1.1.65, from Maven Central; `libopenxr_loader.so` is packaged in the APK) | Apache-2.0 (headers dual-licensed Apache-2.0 / MIT); Apache-2.0 is compatible with GPLv3 | https://github.com/KhronosGroup/OpenXR-SDK |

Components added by this repository for the XR shell are listed above as they are introduced (so far the Khronos
OpenXR headers/loader). The XR shell's own sources (`xr/`) are GPL-3.0-or-later like the rest of this repository.

Only the libraries actually linked into the Android build matter for the shipped APK. Python scripting
(pybind11) and plugin hosting are disabled on Android by upstream.

## Source for distributed binaries

Every APK published from this repository is built from a tagged commit. The corresponding source is
that commit of this repository together with the pinned commit of the `external/BespokeSynth`
submodule (`git clone --recurse-submodules`, then `git checkout <tag>` and
`git submodule update --init --recursive`).

## Trademarks

"Bespoke Synth", "XREAL", "AURA" and "Android" are names of their respective owners. This project is an
unofficial port and is not affiliated with or endorsed by them.
