# hdrspace

**HDR photography for daylight and visual comfort research on macOS and Windows.**
Merge a camera bracket, measure luminance, locate glare sources and compare how much of a view remains visible.

[Download hdrspace 1.1](https://github.com/dhkim-research/hdrspace/releases/tag/v1.1) · [User guide](docs/usage.md) · [Example HDR](mergehdr/tests/crossplatform/data/a47.hdr) · [Command line](mergehdr/README.rst)

![The courtyard in Perceptual maps with the original on the left and the L cone response on the right](docs/images/04-perceptual-maps.jpg)

*Perceptual maps · Split view of the same courtyard. The right half shows relative L cone response on a logarithmic colour scale.*

## Try it with one image

1. Open [a47.hdr](mergehdr/tests/crossplatform/data/a47.hdr) on GitHub, select **Download raw file** and drop it into hdrspace.
2. Choose **Glare → Analyze** with the default settings. This 512 × 512 fisheye gives **10 sources** and **DGP 0.5585**.
3. Choose **Brightest** and select source **10**. Its marker appears in the sky. Switch to **Most lux** to see which source contributes most to vertical illuminance.

![Glare source 10 selected on the image, with source values and two luminance profiles in the inspector](docs/images/03-glare-panel.jpg)

*Source 10 has the highest luminance. Source 7 contributes more illuminance because it covers a much larger solid angle.*

## Follow the calculation in 1.1

Open **?** in any tool. The diagram follows the current settings. Select a step to inspect it,
or use **Collapse** to keep the path visible while working on the image.
In [Merge HDR](docs/usage.md#merge-hdr), for example, DHT can run once after the merge or
on every frame before it.

![Live Help showing the Viewer log scale, the automatic midpoint and the active settings](docs/images/06-live-help.jpg)

In [Viewer](docs/usage.md#viewer), set the centre colour explicitly or let **Log** use the geometric mean.
In [Tonemapping](docs/usage.md#tonemapping), switching operators updates the preview. **Restore HDR** returns to the linear source.

## Install

Download the archive for your platform from the [latest release](https://github.com/dhkim-research/hdrspace/releases/latest).

| Platform | Package | Start |
| --- | --- | --- |
| Apple Silicon · macOS 26 or later | `hdrspace-macos-arm64.zip` | Unzip and move `hdrspace.app` to Applications. The app is ad hoc signed and has not been notarized. |
| [Windows x64](#windows) | `hdrspace-windows-x64.zip` | Extract the whole folder. Run `hdrspace-windows-x64\bin\hdrspace.exe` with its support files in place. The package is unsigned. |

## Tools in the app

| Task | Tools |
| --- | --- |
| Inspect the image and preview a display rendering | [Viewer](docs/usage.md#viewer) · [Tonemapping](docs/usage.md#tonemapping) |
| Combine exposures and fit a camera profile | [Merge HDR](docs/usage.md#merge-hdr) · [Calibrate](docs/usage.md#calibrate) |
| Set image bounds, projection and angular detail | [Crop & Projection](docs/usage.md#crop--projection) · [Blur](docs/usage.md#blur) |
| Measure light, contrast and visual response | [Glare](docs/usage.md#glare) · [Statistics](docs/usage.md#statistics) · [View Visibility](docs/usage.md#view-visibility) · [Perceptual maps](docs/usage.md#perceptual-maps) |
| Estimate depth, isolate regions or render a scene | [View Volume](docs/usage.md#view-volume) · [AI Segmentation](docs/usage.md#ai-segmentation) · [Create View](docs/usage.md#create-view) |

## Camera RGB to calibrated colour and luminance

[mergehdr](mergehdr/README.rst) implements Stephen Wasilewski’s linearhdr / pylinearhdr
method in C++. LibRaw decodes the sensor data with per-frame black levels and no tone curve
or white balance. Shutter time, aperture and ISO set the relative exposures. A camera profile
can supply measured shutter and aperture corrections, a colour matrix and lens corrections.

For RAW input, the default is **Pixel merge → AHD demosaic**. **Bloom prevent** selects
**Neighborhood merge → DHT demosaic**. [The guide](docs/usage.md#merge-hdr) covers the
reverse order, the raw sensor grid and the separate JPEG/TIFF response path.
The engine also supports measured lens curves, vignetting tables and the command-line
`shadowband` workflow for solar captures.

### Reading luminance

| File | How to recover luminance in cd/m² |
| --- | --- |
| Radiance HDR with known RGB primaries | `179 × (wR × R + wG × G + wB × B) / E` |
| Radiance HDR in standard XYZ units | `179 × Y / E` |
| Calibrated EXR from Merge HDR | Use the weighted RGB sum or the XYZ Y channel directly. The conversion to the photometric scale is already included. |

`E` is the product of the image’s `EXPOSURE=` entries, or 1 if absent. Use the header’s
`LuminanceRGB` weights where supplied. Typical weights are (0.265, 0.670, 0.065) for Radiance
RGB and (0.2126, 0.7152, 0.0722) for linear sRGB. Raw camera RGB has no calibrated luminance
weights. Check a new camera and lens against a luminance meter before relying on absolute values.

[Viewer](docs/usage.md#viewer) can also identify XYZ files already stored in cd/m².
[View Visibility](docs/usage.md#view-visibility) uses its **Input color** selection.
For third-party EXRs, check the producer’s units before interpreting the numbers.

<details>
<summary>How hdrspace reads nested Radiance headers</summary>

Only top-level `EXPOSURE=` and `VIEW=` lines describe the current image. Indented entries
belong to input pictures copied by tools such as `pcomb`. If the current header has no
colour keys, hdrspace looks for them in the nearest copied header.
See [hdrimage.h](mergehdr/hdrimage.h).

</details>

## Based on, and what changed

| Based on | Licence | What hdrspace changed |
|---|---|---|
| [tev](https://github.com/Tom94/tev) (Thomas Müller) | GPL-3.0 | Kept the viewer; added the tool rail, inspectors, analysis panels, colour-space handling, crop/projection and perceptual maps. |
| [linearhdr / pylinearhdr](https://github.com/stephanwaz/linearhdr) (Stephen Wasilewski) | LGPL-3.0 / GPL-3.0 | Re-implemented in C++; added calibration, projection and vignetting tools. |
| [hdrmerge](https://github.com/wjakob/hdrmerge) (Wenzel Jakob) | GPL-3.0 | Used for the fast merge path. |
| evalglare (J. Wienold, Fraunhofer ISE / EPFL) | Evalglare License 3.0 | Ported to C++; angles in degrees; equivalent-luminance and local-only modes added. This software uses a modified version of the source code of evalglare. |
| [HDR-VDP 3](https://sourceforge.net/projects/hdrvdp/) (Rafał Mantiuk) | BSD-3-Clause | Visibility and detectable-contrast stages ported from MATLAB to C++. |
| [ColorVideoVDP](https://github.com/gfxdisp/ColorVideoVDP) (Mantiuk et al.) | MIT | Colour stages (DKL contrast pyramid, castleCSF table, masking, pooling) ported from Python to C++ for the View Visibility colour metrics. Its use of the CIE 2006 cone fundamentals and their L, M, S weights, offered as an option. |
| CIE 2006 cone fundamentals (Stockman & Sharpe 2000), [CVRL](http://www.cvrl.org) | Public research data | The 2-deg table (linss2_10e_1) compiled in for the CIE 2006 option. |
| sRGB spectral primaries (Mallett & Yuksel 2019), as tabulated in [colour-science](https://www.colour-science.org) | BSD-3-Clause (colour-science) | Compiled in and multiplied by CIE D65 as a display-spectrum option. |
| [Radiance](https://www.radiance-online.org/) (LBNL) | Radiance License 2.0 | Command-line tools bundled for `pcond` and rendering. |
| [pfstools](http://pfstools.sourceforge.net/) | GPL / LGPL | Called as external programs for tone mapping. |
| NanoGUI (Wenzel Jakob), NanoVG (Mikko Mononen) | BSD-3-Clause / zlib | Restyled dialogs, menus and tooltips. |

The glare output adds a `dgm`
column, uses the header's `LuminanceRGB`, divides `av_lum_pos2` once, and computes
`r_contrast` (an uninitialised value in the original). Very dark pixels (a few tens of DN)
are slightly more precise than in pylinearhdr because there is no 16-bit TIFF step.

Licence texts for the bundled components are in `hdrspace/assets/licenses`. The Windows
package also gets the BusyBox (busybox-w32) licence note when it is built.

## Windows

The package includes `mergehdr`, Radiance, HDR-VDP data, camera profiles and BusyBox.
**Gaze-based** and **Ward (1997)** are available for tone mapping. The pfstools operators,
AI Segmentation and View Volume are macOS features.

Windows builds run on GitHub Actions with software OpenGL. The 1.1 package passed its
self-test and launch check. A Create View render timed out during Windows testing, so
full rendering on Windows remains unconfirmed. See the [release notes](https://github.com/dhkim-research/hdrspace/releases/tag/v1.1)
and the [Windows command-line guide](mergehdr/README.rst#windows).

## Building

```
hdrspace/   the app (C++, NanoGUI, vendored tev)
mergehdr/   the HDR engine and command-line tool
```

The macOS build requires Xcode command-line tools, CMake, Ninja, pkg-config, and Homebrew OpenEXR,
Imath, jpeg-turbo, little-cms2, Exiv2, LibRaw, Boost (1.90 or newer), FFTW, Eigen and libomp.
pfstools is optional.

Building and packaging also need a runtime payload that is not in this repository.
Place it at `hdrspace-baseline/payload` alongside the two source folders before running CMake.

```
cd hdrspace
python3 tools/build_hdrspace.py --work-dir /tmp/hdrspace-build
```

The [payload manifest](hdrspace/tools/baseline_payload_manifest.json) records the SHA-256
of each file, the Radiance build and the exact Homebrew library versions.
`build_hdrspace.py` checks them before building. The payload includes Radiance, the shared
libraries, HDR-VDP data, AI helpers and camera profiles. Packaging replaces the arm64
`mergehdr` and `mergehdrcore` helpers with builds from this repository.

After a deliberate change of the payload, run the helper checks again
(`mergehdr/tests/crossplatform`) and record it with
`python3 tools/build_hdrspace.py --update-payload-manifest`. The app and its helpers are built
for one macOS version, `MACOS_DEPLOYMENT_TARGET` in `build_hdrspace.py` (26.0). Packaging
writes it as the app's minimum system version and stops if a bundled program or library needs
a newer one.

To build just the engine, start at the repository root.

```
cd mergehdr
cmake -S . -B build-mergehdr -DCMAKE_BUILD_TYPE=Release
cmake --build build-mergehdr -j
```

### Interface checks on macOS

From the repository root, use the installed app to capture the tools and the live Help maps.

```sh
app=/Applications/hdrspace.app/Contents/MacOS/hdrspace
sample=mergehdr/tests/crossplatform/data/a47.hdr
out=$(mktemp -d)
HDRSPACE_GUI_TEST_PASSIVE=1 "$app" --gui-test "$out/tools" --size 1280x800 "$sample"
HDRSPACE_GUI_TEST_PASSIVE=1 HDRSPACE_GUI_TEST_MAP=1 "$app" --gui-test "$out/help" --size 1280x800 "$sample"
```

The app captures its own Metal frames, writes PNGs and `gui-test.txt`, then exits.
Use `HDRSPACE_GUI_TEST_SCALE_UI=1` in place of `HDRSPACE_GUI_TEST_MAP=1` to exercise
the Viewer scale, midpoint and labels.

### Other start options

Image paths after the program name open at start. `--export-create-view-turntable` writes a
Create View turntable video (`--room`, `--view`, `--env`, `--output`, `--size`, `--frames`,
`--fps`, `--zoom`, `--env-alpha`, `--bg`).

## Licence

GPL-3.0 (see `LICENSE`). `mergehdr` keeps its GPL and LGPL texts in `mergehdr/COPYING` and
`mergehdr/COPYING.LESSER`.

Dong Hyun Kim, 2026
