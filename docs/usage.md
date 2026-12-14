# Using hdrspace 1.1

Download the [courtyard HDR](../mergehdr/tests/crossplatform/data/a47.hdr) with **Download raw file**.
Drop it into hdrspace. The left rail selects a tool, the centre shows the image or graph,
and the inspector on the right holds the settings for that tool.

[Live Help](#live-help) · [Viewer](#viewer) · [Tonemapping](#tonemapping) · [Merge HDR](#merge-hdr) · [Calibrate](#calibrate) · [Crop & Projection](#crop--projection) · [Blur](#blur) · [Glare](#glare) · [Statistics](#statistics) · [View Visibility](#view-visibility) · [View Volume](#view-volume) · [Perceptual maps](#perceptual-maps) · [AI Segmentation](#ai-segmentation) · [Create View](#create-view)

The screenshots show the macOS app. See [Windows](../README.md#windows) for platform differences.
Save results you need before closing the app. Closing the window stops running jobs.

## Live Help

Click **?** with a tool selected. A solid line follows the active route. A dashed line shows an
alternative. Click either step to inspect it without changing the settings.

![Viewer Help with Log scale selected and Settings expanded](images/06-live-help.jpg)

- Change a setting in the inspector. Press **Enter** after typing a value. The diagram follows the committed settings.
- Open **Settings** below the diagram to see the values behind the selected route. **Collapse** leaves a compact path over the workspace. **Expand** restores the diagram.
- Use **Shortcuts** for keyboard controls and **About** for version information. Close Help with **×**.

The diagram describes the current setup. It can show a route before input files have been selected.
For a merge with custom arguments, check **Copy command** as well. Extra arguments can override the displayed route.

## Viewer

![Viewer showing a47.hdr, its 180° equidistant projection and the display controls](images/01-viewer.jpg)

**Open** loads an image. The strip below the canvas shows the colour interpretation,
display mode, exposure, projection and field of view. Use **Fit** to see the whole image or
**1:1** to inspect individual pixels.

**Display** controls how the picture looks. Switch between **sRGB**, **Gamma** and **False**.
**Normalize** fits the display to the image range. **Reset** restores the display and view.
Use the channel buttons to isolate components, or **Ungroup** for separate channels.

### Read a false-colour scale

1. Select **False** and turn on **Legend**. Choose **Linear** for equal differences or **Log** for equal ratios.
2. Set **Min** and **Max**. A log scale needs a positive minimum. For 0.1 to 1,000, **Mid · Auto** gives 10 on a log scale and 500.05 on a linear scale.
3. Enter **1** under **Mid** to put 1 at the centre of the palette, as below. The value must lie strictly between the endpoints. Clear it or click **Mid · Reset** to restore automatic placement.
4. Choose **3 labels**, **5 labels** or **10 labels** to print fewer or more numbers. With **Manual**, enter values such as `0.1, 1, 10, 100, 1000`. **Copy legend** copies the scale.

![Turbo log scale with 0.1 at the left, a manual midpoint of 1 and 1000 at the right](images/07-false-colour.jpg)

The labels mark positions on the scale. Changing the label count leaves the colours alone.
With fixed endpoints and midpoint, changing the logarithm base also preserves the colours.
The scale shows display intensity after exposure and offset. To read luminance, use **Pixel values → Luminance**.

### Read the file values

**Pixel values** controls the numbers in the readout, histogram and region statistics.
Check the header interpretation first. Right-drag to select a rectangle, then open
**Measurements**. Use **Histogram** to inspect a range and **Images** to switch files.

<details>
<summary>Unknown colour, XYZ and EXR units</summary>

For a Radiance file with no colour information, use **Interpret file as** in the pixel menu.
Choose the actual encoding. The app asks before writing colour metadata to the header.
The pixels stay unchanged. An EXR with no colour data can remain **Unknown**.

Standard Radiance **XYZ** uses Y in Radiance units. Choose **XYZ (cd/m²)** only when the
file already stores Y on the photometric scale. Exporting a standard Radiance image to EXR
applies `179 / EXPOSURE`. Avoid applying this factor twice.
See [Reading luminance](../README.md#reading-luminance).

</details>

## Tonemapping

Open a linear HDR and select the operator name in the inspector. Changing the operator
updates the preview. Use **Restore HDR** before taking measurements on the original.

![Tonemapping operator picker with Reinhard (2002) selected on macOS](images/08-tonemapping.jpg)

- **Gaze-based** sets exposure from an adaptation region. Check the input interpretation, projection and display response.
- **Ward (1997)** uses Radiance `pcond`. The other file-based operators use pfstools on macOS.
- For file-based operators, use **Preview** to check the working resolution. Use **Render full size** for the full-resolution result. **Input & command** shows the input and invocation.

## Merge HDR

1. Click **Choose RAW, JPEG or TIFF files** and select the frames of one bracket. The image already on the canvas is separate from this file selection.
2. Set **Filename**, **Format** and **Folder**. The default output location is beside the inputs.
3. Keep **Basic** for the defaults. In **Expert**, check the camera **Profile**, **Output color** and **Merge behavior**. Open **?** to inspect the route.
4. Check **Copy command** if needed, then press **Merge**. The completed image opens in the viewer.

![Merge HDR in Basic mode before a bracket has been selected](images/02-merge-hdr.jpg)

### RAW order

**Merge weight** decides which exposures contribute. **Interpolation** chooses the
demosaicing method. The choice of DHT alone does not move demosaicing ahead of the merge.

| Setting | Processing order |
| --- | --- |
| Default | RAW bracket → Pixel merge → AHD demosaic → output |
| Bloom prevent | RAW bracket → Neighborhood merge → DHT demosaic → output |
| Neighborhood + DHT + `--demosaic-first` | RAW bracket → DHT per frame → RGB merge → output |
| Raw grid | Merge sensor samples without demosaicing. Output stays in camera space and fisheye correction is off. |

**Bloom prevent** excludes exposures with nearby clipping. To change the order, keep
**Neighborhood** and **DHT**, leave **Raw grid** off and enter `--demosaic-first` under
**ColorOpt & advanced → Extra arguments**.

| Bloom prevent | With `--demosaic-first` |
| --- | --- |
| ![Help showing Neighborhood merge followed by DHT](images/09-bloom-prevent.jpg) | ![Help showing DHT on each frame followed by RGB merge](images/10-demosaic-first.jpg) |

*Both diagrams show the configuration before file selection. Click either screenshot to enlarge it.*

<details>
<summary>Profiles, output colour and additional corrections</summary>

**Auto (LibRaw)** uses the camera matrix from the input. Choose a [bundled profile](../mergehdr/README.rst#profiles)
or supply measured corrections. Check black and white levels, saturation, ND, raw multipliers,
scale and **XYZCAM** when overriding camera defaults. Use a profile or **Extra arguments**
for a vignetting table and fitted shutter or aperture corrections.

HDR supports `rad`, `srgb`, `xyz` and `raw`. Camera RGB has no `LuminanceRGB` weights.
Merge HDR offers EXR for `rad` and `xyz`, with the factor of 179 already applied.

</details>

### JPEG and 8-bit TIFF

Select a bracket and choose **Fit from bracket**, **sRGB curve** or **Response file** for
an existing hdrgen `.rsp` file. **Save response** writes the response next to the output.
**Match hdrgen** selects the `hdrgen -a` behaviour. Expert controls include **Upper limit**,
**Adjust exposures**, **Clean bad pixels**, **hdrgen decoding** and **ExposureTime**.
This path uses a response curve in place of RAW demosaicing.

## Calibrate

| Tab | Inputs and result |
| --- | --- |
| Color | Match reference and camera HDR images of the same chart. Check corresponding chart cells, reference space and minimizer. Run the fit and use **Copy xyzcam**. |
| Shutter | Supply exposure sequences, sample crops and a channel. Run the fit to obtain the shutter correction. |
| Aperture | Use a common crop, the first sequence as the reference aperture and the shutter correction when available. The fit returns aperture correction pairs. |

Transfer the fitted matrix to **XYZCAM** and corrections to the camera profile or **Extra arguments**.
Running a fit does not add a profile to the menu.

## Crop & Projection

Set the crop with the image handles or the **Left**, **Top**, **Width** and **Height** fields.
Use **Crop** to save the selection. For equisolid-to-equidistant conversion, start from a saved,
cropped square equisolid HDR. Check the projection and use **Convert**. A crop alone preserves the lens projection.

## Blur

For a physical Gaussian, enter pixel size and the desired full width at half maximum (FWHM)
in millimetres. For vision-based blur, check projection and pixels per degree (PPD) for both
axes, then choose the achromatic or experimental DKL colour filter. Check the output path
and press **Run blur**. The source threshold controls highlighting and before/after metrics.
It does not set the blur strength.

## Glare

1. Open the square equidistant [courtyard image](../mergehdr/tests/crossplatform/data/a47.hdr). Check **Analysis settings**. The default threshold is 2,000 cd/m², or five times the task luminance with a task area. Use a mask or zones to restrict the analysis.
2. Press **Analyze**. Read daylight glare probability (DGP), vertical illuminance and background luminance. The metric menus also offer indices such as DGI and UGR.
3. Under **Scene + sources**, select **Brightest** and click source **10**. Then switch to **Most lux** and compare source **7**.

![Source 10 marked in the courtyard with its row and column profiles](images/03-glare-panel.jpg)

| Source | Luminance | Contribution to vertical illuminance |
| --- | ---: | ---: |
| 10 | 53,045.5 cd/m² | 26.59 lx |
| 7 | 5,032.1 cd/m² | 4,900.02 lx |

The small bright region occupies roughly 0.001 sr. Source 7 covers about 1.69 sr.
This is why the two rankings answer different questions.

**Report** shows the table and raw evalglare output. **Copy** copies the report text.
**Save report** writes a glare-source HDR, a CSV and the text report.

## Statistics

1. Choose **Rectangle ROI** for the current selection or the full image. For **Circle**, pick a centre and set the angular radius.
2. Select **Rows + Columns** for a spatial profile or **Ranked** to see the distribution sorted by value. Check **Values** and **Graph settings**, then press **Compute**.
3. Use **Expand graphs** to inspect the plot. **CSV**, **Graph CSV** and **Region HDR** export the statistics, plot data and selected image region respectively.

![Expanded row and column profiles with zoom, Format and Save CSV](images/11-statistics.jpg)

*The upper plot averages each row. The lower plot averages each column. This example uses a rendered preview. Select the linear HDR to measure the scene.*

## View Visibility

1. Choose a **Reference**, a **Test** of the same view and a **White mask**. White pixels mark the area to evaluate. Click **Load pair** and check alignment using **Reference**, **Test**, **Mask** and **Difference**.
2. Open **Viewing conditions**. Set **Input color**, sampling and sensitivity. Choose **CIE XYZ (cd/m²)** only for XYZ data already on that scale. Check the display metric and **Spectrum & colour** settings.
3. Click **Compute visibility**. Read the **Visibility ratio** and **Quality**. Use **Result** and **Show map** to inspect where contrast changed. Use **Export HDR** or **Export step maps** to save results.

![Visibility result for two perspective courtyard views with a white mask and colour metrics enabled](images/05-view-visibility.jpg)

*Here the reference and test are 35° perspective views rendered from [a47.hdr](../mergehdr/tests/crossplatform/data/a47.hdr) and [a64.hdr](../mergehdr/tests/crossplatform/data/a64.hdr). The white mask covers the full frame. The visibility ratio for this pair is 0.401448.*

### PPD from VIEW

**PPD from VIEW (mask centre)** requires a perspective reference (`-vtv`). Sampling varies
across a perspective image. The tool takes the geometric mean of radial and tangential
pixels per degree at the white mask’s centre of mass. A 4,000-pixel-wide, 100° perspective
view has about 29 PPD at the centre and 49 PPD at 45° off axis. For a fisheye, enter the
appropriate PPD manually. The CLI option for automatic sampling is `--ppd auto`.

<details>
<summary>Spectrum, cones and colour metrics</summary>

The default emission spectrum is OLED. Alternatives include a spectrum CSV and Mallett
& Yuksel sRGB primaries with D65. Choose Smith–Pokorny or CIE 2006 cone fundamentals.
**XYZ to RGB** controls whether the contrast stage uses XYZ components directly or converts
to the display primaries first. Perceptual maps shares these options for eye-model maps.

**Colour metrics (ColorVideoVDP)** adds a contrast pyramid with achromatic (A),
red–green (RG) and yellow–violet (YV) channels. The CLI switch is `--color-metrics`.

- **Retention** compares visible test contrast with reference contrast within the mask. A value of 1 indicates equal contrast. Values above 1 can occur with added detail or noise.
- **Colour visibility** measures how much detectable reference colour contrast remains without a detectable colour difference. The calculation applies the HDR-VDP 3 psychometric function to ColorVideoVDP contrasts per pixel. Compare this value across tests using the same settings.
- **ColorVideoVDP** reports whole-image quality in JOD. The reference score is 10.
- **Detail size** lists channel retention by band. Each size is half a period, `1 / (2 × cycles per degree)`. A dash marks a band contributing less than 1% of that channel’s visible reference contrast.

**Export HDR** can also write `NAME_color.hdr`. Its channels carry test contrast (R),
colour visibility (G) and reference contrast (B).

</details>

## View Volume

On macOS, open the interior HDR and check the window distance. Add an aligned, unobstructed
exterior HDR for a paired comparison. **Calculate Image VOS** combines SAM 3 masks for buildings
and greenery with Depth Anything 3 metric depth. Inspect building VOS, greenery VOS and radial
depth. A paired run also compares the two estimates.

Use **Install DA3 Metric** to set up depth estimation. The installer requires Homebrew
Python 3.12 or 3.13. See [AI Segmentation](#ai-segmentation) for the separate SAM 3 runtime.

## Perceptual maps

1. Open a saved Radiance HDR with a known colour interpretation. Select **L cone** and check **Sampling**. The 512-pixel, 180° courtyard has about 2.84 pixels per degree.
2. Click **Compute map**, then select **Split**. Move the divider across the same part of the scene. **Original** and **Map** show each side alone.
3. Compare **Log** with **Linear** or **False colour** with **Grey**. Open **Statistics** for the numeric range. **Save HDR** writes the linear map with its settings.

![Original courtyard on the left and a logarithmic false-colour L cone response on the right](images/04-perceptual-maps.jpg)

| Map | Readout |
| --- | --- |
| L cone, M cone, Rod | Relative photoreceptor responses |
| L+M | Sum of the cone responses |
| Adaptation | Local adaptation luminance in cd/m² |
| Detectable contrast | Contrast above the visibility threshold in one picture |
| Eqv. luminance | Equivalent luminance in cd/m². Uses colour alone and skips the PPD model. |

## AI Segmentation

On macOS, the MLX SAM 3 runtime belongs in
`~/Library/Application Support/hdrspace/mlx-sam3-runtime`.

Enter a prompt such as `window, bright window` or mark a positive point. Negative points
exclude unwanted regions. Choose the mask fit and detail, then press **Generate**.
Review the candidates before applying **Replace**, **Add** or **Subtract** to the Glare mask.
Subtraction requires an existing mask. **Export HDR** saves a separate mask.

## Create View

1. Select a Radiance **Room**, a **View** and an **Environment**. Inspect the camera in **3D view** and **Top view**.
2. Use **Quick render** to check framing in **Preview**. The **Material editor** can preview edits. **Write to source** changes the scene file.
3. Set the output size and HDR path, then use **Run render**. The regular route uses an overture and a final pass. **Fast direct** changes that route. Check **?** for the active output steps.

![Create View showing the room geometry, camera and materials from the example scene](images/12-create-view.jpg)

*This example uses the [sample room and view](../.github/scripts/scene) with the courtyard as the environment. See the [Windows rendering note](../README.md#windows).*

## Command line

`mergehdr run` writes a Radiance HDR. The app handles the optional conversion to EXR.
The [engine guide](../mergehdr/README.rst) covers camera profiles and worked examples.

```sh
mergehdr --help
mergehdr run -o raw-output.hdr *.CR3
mergehdr run -response fit -o jpeg-output.hdr *.JPG
```

Calibration commands include `chartcells`, `colorcalibrate`, `shutter` and `aperture`.
Other commands include `makelist`, `hdrcrop`, `rotate`, `extract`, `convertprojection`,
`shadowband`, `evalglare`, `view_visibility`, `view-vos-calculation` and `perceptualmap`.
