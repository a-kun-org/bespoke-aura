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

Components added by this repository for the XR shell will be listed here as they are introduced
(for example the Khronos OpenXR headers/loader, Apache-2.0, which is compatible with GPLv3).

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
