# Using hdrspace

This guide walks through a typical session: look at an HDR image, make one from RAW files, then
analyse it. The screenshots use a 180° fisheye capture of a courtyard.

The window always has the same layout. The **tool rail** is on the left (View, Capture,
Process, Analyze, Masks, Scene). The **canvas** is in the middle, with a strip of open images
underneath. The **inspector** for the current tool is on the right. **Open…** at the top
loads HDR and EXR files and the usual image formats (PNG, JPEG, TIFF, PFM, …), and you can
also drop files onto the window. **Export image** saves the current image; a Radiance picture
saved as EXR is written in cd/m² (× 179 ÷ `EXPOSURE`), like the EXR output of Merge HDR. The
gear button opens **Settings** (tool locations), and **?** opens the help window with all
keyboard shortcuts. Closing the window also stops the work that is still running: a merge, a
Create View render, a shell command of a tool or the AI helper.

---

## 1. Look at an image (Viewer)

![Viewer with the Pixel values menu open](images/01-viewer.jpg)

- **Display**: **sRGB**, **Gamma** or **False** colour. **Legend** shows the false-colour
  scale. **Normalize** stretches the image to its own range and **Reset** puts exposure and
  offset back to zero and gamma back to 2.2, and resets zoom and pan.
- **Pixel values** sets which numbers you read when you hover, in the histogram and in region
  statistics. It does not change the file.
  - *Rad (header)* shows the values as stored, in the colour space the header declares.
  - *Raw*, *Rad*, *sRGB* and *XYZ* convert to that space.
  - *Luminance* gives Y in cd/m². Radiance files are scaled by 179 here.
- **Region (ROI)**: right-drag on the image to get mean / min / max / std of a region.
- **Channels** switches R, G, B and A on and off (**Ungroup** splits the current channel group
  into single channels), **Highlight range** under the histogram marks the pixels between two
  values, and **Images** lists the open files.
- The bar under the canvas shows the file's colour space, tone mapping, exposure, projection
  and field of view (read from the `VIEW` header).

**Files without colour information.** If a file has no primaries or colour header, the colour
shows as *Unknown* and conversions are turned off, because hdrspace does not guess. For a
Radiance file (`.hdr`, `.pic`, `.rgbe`), use **Interpret file as** in the same menu to say
what it is: Radiance RGB, sRGB / Rec.709, XYZ, XYZ (cd/m²), Raw (camera), or Luminance
(cd/m²). An EXR without colour data stays *Unknown*. Plain *XYZ* means Radiance units
(cd/m² ÷ 179), which is how
mergehdr and Radiance write XYZ. Choose *XYZ (cd/m²)* only for XYZ files that another
program saved directly in cd/m². hdrspace then adds one or two lines (`PRIMARIES=` and `HDRSPACE_COLOR=`) to
the header. It asks before writing and leaves every other header line and all pixel data
unchanged.

## 2. Make an HDR image from RAW files (Merge HDR)

![Merge HDR with the Expert settings](images/02-merge-hdr.jpg)

1. **Choose RAW, JPEG or TIFF files**: select every frame of one bracket. For JPEG or 8-bit TIFF frames, choose the
   **Response**: *Fit from bracket* (hdrgen's polynomial), *sRGB curve*, or an hdrgen **Response
   file**. **Match hdrgen** repeats every step of `hdrgen -a`, and **Save response** writes the
   response next to the output as `.rsp`. In *Expert*, the hdrgen steps can be switched one by
   one: **Upper limit**, **Adjust exposures**, **Clean bad pixels**, **hdrgen decoding** and
   **ExposureTime**. Profiles and the RAW settings are greyed out for JPEG frames.
2. **Output**: set the file name, format and folder. By default the result goes next to the
   RAW files.
3. **Fine-tune**: *Basic* is enough for most brackets. *Expert* lets you choose:
   - the camera **Profile**: *Auto (LibRaw)* uses the matrix from the RAW file, or pick one of
     the bundled profiles;
   - the **Output colour** (`rad`, `srgb`, `xyz`, or `raw` camera RGB, which has no
     `LuminanceRGB`);
   - under **Merge behavior**, the **Interpolation** (AHD or DHT demosaicing) and the
     **Merge weight** (*Pixel*, or *Neighborhood* against sensor bloom). **Bloom prevent**
     sets *Neighborhood* with DHT;
   - **Fisheye correction**;
   - black, white, saturation and ND values, **Raw grid**, **Scale**, **Raw multipliers**,
     **XYZCAM**, and **Extra arguments** for any other `mergehdr run` option. **Command**
     shows the whole command line (**Copy command**).
4. Press **Merge**. The result opens in the viewer when it is done. EXR output (Radiance RGB
   or XYZ only) is written in cd/m² (× 179) with the primaries as EXR chromaticities, for
   software outside Radiance.

Run **Calibrate** first if you need it. It fits a colour matrix from a photographed chart, and
the real shutter times and apertures of your camera. The results are shown as text (Color
also has **Copy xyzcam**). To use them in Merge HDR, enter them in **XYZCAM** or **Extra
arguments**: the Profile menu lists only *Auto (LibRaw)* and the bundled profiles.

**About luminance.** The output is in Radiance units in every colour space, and the header
records the luminance weights as `LuminanceRGB`. The [README](../README.md#camera-rgb-to-calibrated-colour-and-luminance)
explains how to get cd/m² from those weights for each colour space.

## 3. Glare

<img src="images/03-glare-panel.jpg" alt="Glare inspector after Analyze" width="300" align="right">

1. Open a square equidistant (angular fisheye) HDR image, as mergehdr writes it. Other
   images are refused unless **Force** (`-f`) is ticked.
2. Leave **Threshold** blank to use evalglare's default (2000 cd/m², or 5 × the task
   luminance if you set a task area). **Advanced** has the radius, zones, masks, task area and
   the other evalglare flags.
3. Press **Analyze**.

The **Result** row shows DGP, vertical illuminance E_v and background luminance L_bg. Each
small menu switches to another metric (UGR, DGI, CGI, VCP, …). **Glare sources** lists each source with
its solid angle, luminance and position index. Click a row to highlight that source on the
canvas.

**Report** opens the full evalglare output as a table or as raw text, and **Copy** puts it on
the clipboard. **Profile** plots luminance along rows and columns. **Save** writes three files
next to the image: the glare-source HDR, a CSV and the text report.

<br clear="right">

## 4. Perceptual maps

![Perceptual maps: L+M cone response in false colour](images/04-perceptual-maps.jpg)

These maps show what the early stages of HDR-VDP 3 compute for one picture:

| Map | What it shows |
|---|---|
| L cone, M cone, Rod | Photoreceptor responses after the eye's optics (glare spread), relative units |
| L+M | Sum of the cone responses, close to perceived brightness |
| Adaptation | Local adaptation luminance, cd/m² |
| Detectable contrast | Contrast that is above the visibility threshold at each pixel |
| Eqv. luminance | Equivalent luminance, as in the Glare tool's equivalent-luminance mode, cd/m² |

1. Pick a map.
2. Check **Pixels / degree**. For an angular fisheye (`-vta`) or perspective `VIEW` header,
   hdrspace fills it in (image width ÷ horizontal field of view); other images get 30. You can
   overwrite it. Maps that depend on viewing distance need a realistic value.
3. Press **Compute map**.

Under **Display**, switch between the **Map** and the **Original** image, **False colour** and
**Grey**, and a **Log** or **Linear** scale. The colour ramp spans the 1st to 99th percentile of
the non-zero values. On a log scale it covers at most four decades, so the dark corners of a
fisheye image don't stretch it. **Result** lists min, median, mean and max. **Save HDR**
writes the map as a grey Radiance HDR file and records the settings in its header.

The picture must be a saved Radiance file (`.hdr`, `.pic`, `.rgbe`) whose colour space is
known (Rad, sRGB, XYZ or Luminance). For an *Unknown* file, choose it in the inspector's
**Assign colour** menu.

## 5. View Visibility

![View Visibility before loading a pair](images/05-view-visibility.jpg)

This compares two pictures of the same view, for example with blinds up (**Reference**) and
down (**Test**). It tells you how much of the detectable contrast in the view is still visible.

1. Choose the **Reference**, **Test** and a **White mask**. The mask is an HDR image that is
   white where the view counts, such as the window area. Then press **Load pair**
   (**Clear compare** removes the pair from the canvas).
2. Set the viewing conditions: **Input color**, **PPD** (pixels per degree), sensitivity and
   output detail. For Input color, Radiance RGB, linear sRGB and CIE XYZ are read in Radiance
   units (× 179). CIE XYZ (cd/m²) is for XYZ files that already hold cd/m². Header
   `EXPOSURE=` lines are always undone. **Display metric** (E, AE, SE, RAE, RSE) and **Show
   map** (RGB, Visibility, Test contrast, Reference contrast) choose what the canvas shows,
   and **Advanced (spectrum, colour)** sets how colour becomes cone responses: **Primaries**
   (the emission spectra in the **Spectrum** CSV, by default the OLED that HDR-VDP 3 uses for XYZ
   input, or the built-in Mallett & Yuksel 2019 sRGB primaries times CIE D65, whose white is the
   D65 spectrum), **Cones** (Smith-Pokorny 1975, HDR-VDP 3's own and the default, or CIE 2006,
   Stockman & Sharpe, as in ColorVideoVDP) and **XYZ to RGB** (Direct, the default, feeds X, Y, Z
   to the display's R, G, B in the contrast step; HDR-VDP 3 convert turns XYZ into the display's
   RGB first, as HDR-VDP 3 and the quality step do). Perceptual maps have the same choices.
3. Press **Compute visibility**.

The result is a **Visibility ratio** and a **Quality** score. The tabs above the canvas switch
between Reference, Test, Mask, Difference and the Result map. **Export HDR** and **Export step
maps** save the maps for use elsewhere.

### PPD from VIEW

**PPD from VIEW (mask centre)** takes the pixels per degree from the reference's `VIEW=` line
instead of the PPD box. It needs a perspective view (`-vtv`). In a perspective picture the PPD
grows away from the centre, so the value is taken at the white mask's centre of mass. It is the
geometric mean of the radial and tangential PPD there, the PPD of a square pixel with the same
solid angle. For a picture 4000 pixels wide with a 100° view, the centre has 29 PPD and a point
45° off axis about 49. After computing, the PPD box shows the value used.

### Colour metrics (ColorVideoVDP)

**Colour metrics (ColorVideoVDP)** adds results from the colour stages of ColorVideoVDP
(Mantiuk et al. 2024), ported to C++. ColorVideoVDP splits the picture into an achromatic
channel (A) and two colour-opponent channels, red-green (RG) and yellow-violet (YV). It compares
them band by band with a contrast sensitivity function and contrast masking. It has no rods, eye
optics or age, unlike the HDR-VDP 3 stages above. The two complement each other: HDR-VDP 3 tells
how much detail stays visible, ColorVideoVDP how much colour does.

- **Retention A / RG / YV**: how much of the reference's visible contrast the test keeps inside
  the mask, per channel. 1 means the same and 0.5 half the contrast. Above 1, the test has more
  visible contrast, for example from noise. Each picture's contrast sensitivity is taken at its
  own luminance. A darker test (dark glass, a fabric) therefore loses visible contrast even when
  its relative contrast is unchanged.
- **Colour visibility**: the Visibility ratio for colour. It is the share of the reference's
  detectable colour contrast where the test shows no detectable colour difference. A colour
  shift of the whole view, as from tinted glass, counts. ColorVideoVDP gives no probability per
  pixel, so this uses HDR-VDP 3's psychometric function on ColorVideoVDP's contrasts, per pixel
  and without spatial pooling. It reacts more strongly than the Visibility ratio: a 2 % tint
  already gives about 0.4. Compare it between tests, not with the Visibility ratio.
- **ColorVideoVDP**: the quality of the whole picture in JOD, as pycvvdp computes it. 10 means
  no visible difference.
- **Detail size** table: one row per band of the contrast pyramid. The detail size is half a
  period, 1/(2 × cpd). Each row gives the retention of A, RG and YV in that band. A dash marks a
  band that holds under 1 % of the reference's visible contrast in that channel.

**Show map** then also offers Colour visibility, Colour test contrast and Colour reference
contrast. They come from a second file, which **Export HDR** saves as `NAME_color.hdr`
(R colour test contrast, G colour visibility, B colour reference contrast). With both options
off, every result is the same as before. On the command line the options are `--ppd auto` and
`--color-metrics` of `mergehdr view_visibility`.

---

## Other tools

- **Tonemapping**: previews with the pfstools operators and Radiance `pcond`, with their
  default or man-page example settings.
- **Crop & Projection**: crop, and convert a cropped square equisolid fisheye to equidistant.
- **Blur**: physical (mm) or vision-based blur, with a glare-source threshold (source solid
  angle before and after) and row and column profile graphs.
- **Statistics**: whole-image, rectangle, circle (by opening angle) or mask statistics, row
  and column profiles, and CSV, Graph CSV and Region HDR export.
- **AI Segmentation**: SAM 3 masks from a text prompt (default "window, bright window") or
  clicked points, applied to the Glare mask (Replace, Add or Subtract).
- **View Volume**: segments buildings and greenery (SAM 3), estimates depth (Depth Anything 3)
  and computes the image VOS maps. Depth Anything 3 is installed with the **Install DA3
  Metric** button (needs Homebrew Python 3.12 or 3.13). SAM 3 needs an MLX SAM3 runtime that
  is already in `~/Library/Application Support/hdrspace/mlx-sam3-runtime`. AI Segmentation and
  View Volume are not in the Windows build, nor are the pfstools operators in Tonemapping.
- **Create View**: render a Radiance scene from a chosen view, with a 1000 px quick render, a
  Fast direct mode and a **Material editor** that previews a changed material and can write it
  back to the scene file (**Write to source**).

## Command line

Merge HDR and Calibrate are also available from `mergehdr`. `mergehdr run` always writes a
Radiance HDR; the EXR output of Merge HDR is converted inside the app.

```
mergehdr --help
mergehdr run ...            # RAW or JPEG bracket -> HDR (JPEG: -response or -hdrgen)
mergehdr colorcalibrate ... # chart -> colour matrix
mergehdr shutter ... / mergehdr aperture ...
```

The other subcommands are `makelist`, `chartcells`, `hdrcrop` (also rewrites the `VIEW` line
for the crop), `rotate`, `extract`, `convertprojection`, `shadowband`, `evalglare`,
`view_visibility`, `view-vos-calculation` and `perceptualmap` (see `mergehdr --help`).
