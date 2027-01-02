# What is in the Windows installer

Each part with its license, for the Windows installer that `.github/workflows/openprinthq-windows.yml` builds. That run also
lists every program file it installed, with the maker and version the file names (`parts.csv`, kept with the run). The whole app
is under AGPL-3.0 (`LICENSE.txt`), and each part below allows that.

## The app

| Part | License |
| --- | --- |
| OpenPrintHQ's changes, OrcaSlicer, Bambu Studio, PrusaSlicer, Slic3r | AGPL-3.0 |
| Printer, filament and process profiles, models and textures in `resources/` | AGPL-3.0, from OrcaSlicer |
| The numbers in the filament profiles under `OpenPrintHQ/Polymaker` | MIT, from [Polymaker-Preset](https://github.com/Polymaker3D/Polymaker-Preset), Copyright (c) 2026 Polymaker |

## Libraries built from source (`deps/`)

| Part | License |
| --- | --- |
| Assimp | BSD-3-Clause |
| async_mqtt, Boost | BSL-1.0 |
| Blosc, cereal, OpenEXR | BSD-3-Clause |
| CGAL | GPL-3.0-or-later and LGPL-3.0-or-later |
| curl | curl license |
| Draco, OpenCV, OpenSSL, oneTBB | Apache-2.0 |
| Eigen, libdatachannel, OpenVDB | MPL-2.0 |
| Expat | MIT |
| GLFW, zlib | Zlib |
| GMP, MPFR | LGPL-3.0-or-later |
| libjpeg-turbo | IJG and BSD-3-Clause |
| libnoise | LGPL-2.1-or-later |
| libpng | libpng license |
| NLopt | LGPL-2.1-or-later and MIT |
| Open CASCADE | LGPL-2.1 with the Open CASCADE exception |
| Python | PSF-2.0; it brings libffi (MIT) and SQLite (public domain) |
| Qhull | Qhull license |
| SolveSpace library | GPL-3.0-or-later |
| wxWidgets, wxInspector | wxWindows Library Licence |

## Libraries in the source (`deps_src/`)

| Part | License |
| --- | --- |
| admesh | GPL-2.0-or-later |
| Anti-Grain Geometry 2.4 | BSD-3-Clause |
| Clipper2 | BSL-1.0 |
| earcut | ISC |
| fast_float | Apache-2.0, BSL-1.0 or MIT |
| GLU tessellator | SGI-B-2.0 |
| hidapi | GPL-3.0, BSD-3-Clause or its original license |
| Dear ImGui, ImGuizmo, MD4C, miniz, nlohmann/json, QOI, semver, Shiny, unordered_dense | MIT |
| libigl | MPL-2.0 |
| libnest2d | LGPL-3.0 |
| MCUT | GPL-3.0-or-later |
| mdns, stb_dxt | public domain |
| NanoSVG | Zlib |
| pybind11 | BSD-3-Clause |

## Programs taken ready-made

| Part | Where from | License |
| --- | --- | --- |
| FFmpeg 7.0 (`avcodec`, `avformat`, `avutil`, `swresample`, `swscale` and others) | [FFmpeg-Builds-Orca](https://github.com/Noisyfox/FFmpeg-Builds-Orca), built from FFmpeg's source | GPL-3.0-or-later |
| uv | [astral-sh/uv](https://github.com/astral-sh/uv), checked against a fixed checksum | Apache-2.0 or MIT |
| WebView2 loader | Microsoft's WebView2 SDK | BSD-3-Clause |
| Visual C++ runtime | Microsoft | part of the system, redistributable |

Bambu Lab's closed networking plugin is not in the installer, and nothing in the app needs it.
