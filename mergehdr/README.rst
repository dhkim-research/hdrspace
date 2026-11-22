========
mergehdr
========

``mergehdr`` is a C++ command-line tool for turning a RAW exposure bracket
into an HDR image while keeping exposure scaling and camera color conversion
in the same pipeline.

What it does
------------

- loads a RAW bracket directly from camera files
- computes effective exposure from shutter, aperture, ISO, and calibration terms
- merges the sequence into HDR radiance values
- converts from camera space into ``rad``, ``srgb``, ``xyz``, or ``raw``
- can reproject an equisolid fisheye image into an equiangular view
- writes Radiance HDR output with reproducible header metadata
- includes native calibration tools for shutter, aperture, and color fitting

Run modes
---------

``mergehdr`` has two practical run modes:

- default mode
  fast merge (``--merge-weight pixel``) with AHD demosaicing
- ``--bloom-prevent``
  ``--merge-weight neighborhood`` with DHT demosaicing: a frame is left out wherever a
  nearby pixel is clipped, which protects highlights from sensor bloom

The older values ``hdrmerge`` and ``linearhdr`` are still accepted for ``--merge-weight``.

Typical usage::

   mergehdr -profile R5m2 run "*.CR3" > out.hdr
   mergehdr -profile R5m2 run --bloom-prevent "*.CR3" > out.hdr
   mergehdr run --colorspace xyz --no-fisheye "*.CR3" > out.hdr

Profiles
--------

``profiles/`` holds presets for the cameras the author calibrated. Each preset
sets the sensor levels and the colour matrix. Some also set the crop and the
fisheye remap, or hold fitted shutter and aperture corrections.

``R5m2`` is the setup mergehdr was tested with:

- camera: Canon EOS R5 Mark II
- lens: Canon EF 8-15mm f/4L Fisheye USM, on a Kolari drop-in EF-RF adapter
- filter: the Kolari Clear drop-in filter

``R5m2ND3`` is the same setup with the Kolari Pro ND3 (ND 3.0) drop-in filter
for bright skies. It adds ``nd = 3.0`` and has its own colour matrix.

The other presets come from the author's own calibrations of other cameras:

- ``D70``: Canon EOS 70D with the Sigma 4.5mm f/2.8 EX DC HSM Circular Fisheye.
  ``D70ND3`` adds a Kodak Wratten ND 3.0 filter.
- ``R5``: Canon EOS R5 with the Canon RF 5.2mm F2.8 L Dual Fisheye, without a
  filter. The preset keeps the whole frame with both circles. The lens is
  equidistant, so it needs no fisheye remap.
- ``5DSR`` and ``5DSRND3``: Canon EOS 5DS R with the Canon EF 8-15mm f/4L
  Fisheye USM, without and with an ND 3.0 filter.
- ``Pi5``: Raspberry Pi 5 (16 GB) with a Sony IMX219 camera module and the
  Entaniya RP-L220 fisheye lens. Its crop is a 2016 x 2016 pixel square near
  the sensor centre, and it has no fisheye remap.

``R5m2`` and ``R5m2ND3`` were calibrated with the electronic shutter. ``D70``,
``D70ND3``, ``R5``, ``5DSR`` and ``5DSRND3`` were calibrated with the mechanical
shutter. Take the photos with the same shutter as the preset.

For the 70D with a Kodak Wratten ND 2.0 filter, use ``D70ND3`` and set ``nd`` to
2.0. The colour matrix then still comes from the ND 3.0 fit.

Every camera body and lens differs a little. For example, the author's two 70D
bodies needed crop windows 29 pixels apart horizontally and 10 vertically. Use
these presets as a starting point, not as a calibration of your own equipment.
For measurements, make your own preset with the calibration tools below.

JPEG brackets (hdrgen)
----------------------

``mergehdr`` also merges JPEG brackets and 8-bit TIFF brackets (uncompressed
RGB, as ``dcraw -T`` writes them). It follows Greg Ward's hdrgen
(radiance-org/hdrgen, BSD-3) step by step: the camera response fit, the use of
the exposures, the weights and the floor, and the bad-pixel cleaning. The
options below apply to both kinds of frames; only ``-jpeg-decode`` concerns
JPEG alone. These frames need a camera response, given with ``-response``:

- ``-response fit`` fits hdrgen's polynomial to the bracket.
- ``-response srgb`` uses the sRGB curve.
- ``-response FILE`` reads an hdrgen ``.rsp`` file.

``-hdrgen`` runs every hdrgen step as ``hdrgen -a`` does, that is, with
alignment off, which suits tripod brackets. On the same JPEG files it picks
hdrgen's patches, fits hdrgen's response curve to the last printed digit, and
gives hdrgen's merged pixels within the precision of the Radiance HDR format.
Each step can also be chosen on its own:

- ``-jpeg-limits clip|hdrgen`` sets where the weights end at the bright side.
  ``clip`` (the default) leaves a frame out wherever a channel within two pixels
  reaches the bracket's clip level. ``hdrgen`` uses hdrgen's limit from each
  frame's histogram (code 232 minus 16 or lower).
- ``-exposure-adjust`` re-estimates the exposures from the image, as hdrgen does
  unless it runs with ``-e``. A step between neighbouring frames changes by at
  most 8 %, or 33 % when the aperture changes too.
- ``-clean-bad-pixels`` adds hdrgen's bad-pixel cleaning, which hdrgen runs
  whenever alignment is off.
- ``-exif-time exposuretime`` takes the exposure time from EXIF ExposureTime,
  as hdrgen does, instead of ShutterSpeedValue.
- ``-jpeg-decode hdrgen`` decodes the JPEG files as hdrgen does. hdrgen adds
  random noise to the luminance DCT coefficients to hide JPEG blocking, and it
  draws this noise from the same random sequence as its patch search.
- ``-write-response FILE`` saves the response used as an ``.rsp`` file.

``-hdrgen`` also implies ``--no-correct``, because hdrgen takes the EXIF
exposure time and f-number as they are. An option given with ``-hdrgen`` still
wins, and ``-no-exposure-adjust`` and ``-no-clean-bad-pixels`` turn those two
steps off.

Three things differ from hdrgen on purpose. First, ``mergehdr`` warns when the
response fit rests on fewer than 50 patches; hdrgen then fits very few points
without a warning. Second, the random sequence is the same on macOS and
Windows, so a bracket gives the same result on both. Third, a profile's
``xyzcam`` is a RAW camera matrix, so JPEG frames keep the sRGB primaries.

Typical usage::

   mergehdr run -hdrgen -o out.hdr *.JPG
   mergehdr run -response camera.rsp -o out.hdr *.JPG
   mergehdr run -response fit -write-response camera.rsp -o out.hdr *.JPG

Lens projection
---------------

``convertprojection`` converts a merged fisheye HDR between projections. A
measured lens curve can be given as four coefficients of
``rho=C1*phi+C2*phi^2+C3*phi^3+C4*phi^4``, with ``phi`` in radians::

   mergehdr convertprojection --equisolid --equidistant \
     -p C1 C2 C3 C4 -o corrected.hdr uncorrected.hdr

Source and target radii default to half the square input width. Use
``--source-radius`` and ``--target-radius`` only when the fisheye disk or the
90-degree target radius differs from that.

Vignetting correction
---------------------

``-vfile``/``--vfile`` accepts the same angle-table format as
``pylinearhdr``: either ``angle factor`` or ``angle red green blue``. The
table is linearly interpolated (and linearly extrapolated beyond its endpoint)
at 180-degree equiangular pixel-center angles, then multiplied into the
destination RGB image after any fisheye or calibrated lens projection::

   mergehdr -profile R5m2 run \
     -vfile /path/to/F-22_vignetting.txt \
     -o corrected.hdr "*.CR3"

The output header preserves ``VIEW`` and records ``VIGNETTING_CORRECTION``.
The final HDR must be square. A ``vfile`` key may also be placed in the
``[globals]`` section of a mergehdr config/profile.

Calibration tools
-----------------

``mergehdr`` also provides native calibration commands that stay outside the
normal merge hot path:

- ``mergehdr shutter``
  estimates ``shutterc`` from RAW samples
- ``mergehdr aperture``
  estimates ``fo`` aperture correction pairs
- ``mergehdr colorcalibrate``
  fits candidate ``XYZCAM`` matrices from HDR or TSV reference/test data
- ``mergehdr chartcells``
  detects a cropped 6x4 chart grid and writes cell rectangles

Experimental image VOS (SAM3 + DA3Metric)
-----------------------------------------

``bin/mergehdr-image-vos`` estimates radial metric depth from an HDR view and
combines it with separate building and greenery masks. It is independent of
``view_visibility``: the latter compares visible contrast between two HDR
images, while image VOS estimates scene volume from one segmented view.
Radiance ``VIEW=`` metadata is read automatically: ``-vta`` images use an
equidistant solid-angle map and five perspective DA3 tiles, while ``-vtv``
images use an exact perspective solid-angle map and direct DA3 inference.

On Apple Silicon, install the isolated MPS runtime and the official
``depth-anything/DA3METRIC-LARGE`` weights once::

   bin/mergehdr-image-vos install

Then run the existing hdrspace SAM3 segmentation and DA3/VOS analysis in one
command::

   bin/mergehdr-image-vos auto \
     --input view.hdr \
     --output-dir view_image_vos

When a matching exterior HDR is available, paired mode analyzes both images,
angularly reprojects the exterior depth and masks into the interior VIEW, and
reports building/greenery depth and VOS differences::

   mergehdr view-vos-calculation \
     --interior room_view.hdr \
     --exterior exterior_view.hdr \
     --window-distance 1.5 \
     --window-mask window.png \
     --output paired_image_vos

``--window-mask`` is optional. When supplied, white pixels define the glazing
view included in building/greenery VOS and black pixels exclude walls, frames,
and other interior occlusions; PNG and HDR masks are supported. When it is
omitted, the full valid Radiance ``VIEW`` is used, preserving the existing
behavior. If ``--window-distance`` is omitted, the command asks for y/n
confirmation before using a DA3 image-based estimate.

``pair_comparison.json`` preserves both unmodified DA3 results and adds an
exterior reference corrected from the glazing plane to the interior observer.
``pair_depth_comparison.png`` places the internal DA3 result beside the aligned
exterior reference. Radiance ``VIEW`` direction/up metadata is used when it is
available; otherwise paired mode assumes that the two view centres and
orientations are already registered. The distance correction assumes that the
exterior camera was located at the glazing plane.

Alternatively, analyze a 180-degree equidistant image using reviewed masks
exported by SAM3::

   bin/mergehdr-image-vos analyze \
     --input view.hdr \
     --building-mask building.png \
     --greenery-mask greenery.png \
     --output-dir view_image_vos

For hdrspace candidate folders, replace the mask arguments with
``--building-candidates`` and ``--greenery-candidates``. The helper uses five
overlapping rectilinear tiles rather than sending the distorted fisheye image
directly to DA3. ``image_vos.hdr`` holds the per-pixel building and greenery VOS
in its R and G channels (B is 0, because an RGBE pixel shares one exponent);
the radial depth is in ``depth_m.hdr``. ``result.json`` contains the totals and
model/runtime provenance.

The implemented per-pixel calculation is
``dV = solid_angle_sr * max(radial_depth_m^3 - glazing_depth_m^3, 0) / 3``.
``result.json`` reports ``V_built`` and ``V_greenery`` as the primary results.
View satisfaction is not calculated by default because the regression
coefficients have not yet been established. Once coefficients are calibrated,
provide all three optional satisfaction arguments to evaluate
``a log10(1 + V_built) + b log10(1 + V_greenery) + c``. Depth is clipped to
100 m by default because VOS is cubic in distance. Monocular metric depth is
an estimate, so results should be calibrated against known distances
before they are used as measured physical data.

For an image without Radiance projection metadata, provide the geometry
explicitly, for example ``--projection perspective --horizontal-fov 100``;
the vertical FOV is derived from the image aspect ratio. Explicit
``--horizontal-fov`` and ``--vertical-fov`` values override header values.

Repository layout
-----------------

- ``mergehdr_cli.cpp``
  user-facing CLI
- ``main.cpp``
  core entry point
- ``input.cpp``
  RAW loading and metadata collection
- ``hdr.cpp``
  merge, demosaic, color, and reprojection stages
- ``output.cpp``
  HDR and EXR writers
- ``camera_detect.cpp``
  native camera-matrix detection from the first RAW file
- ``profiles/``
  saved camera and workflow profiles
- ``bin/mergehdr``
  small launcher for the local build
- ``bin/mergehdr-image-vos``
  Apple-Silicon SAM3/DA3Metric image-VOS launcher
- ``tools/da3_vos_helper.py``
  fisheye tiling, metric-depth stitching, and VOS calculation
- ``Eigen/``
  bundled header-only dependency

Build
-----

Requirements:

- CMake
- OpenEXR
- Exiv2
- LibRaw
- JPEG
- Boost filesystem and program_options
- Eigen
- OpenMP support is used when available
- no separate optimizer package is required for ``colorcalibrate``;
  the needed SLSQP sources are bundled in ``third_party/nlopt_slsqp/``

Build locally::

   cmake -S . -B build-mergehdr -DCMAKE_BUILD_TYPE=Release
   cmake --build build-mergehdr -j

The local launcher in ``bin/mergehdr`` expects the binary to live in
``build-mergehdr/``.

Windows
-------

GitHub Actions builds the command-line tools for 64-bit Windows (MSYS2 UCRT64, GCC) on every
change to ``mergehdr`` and compares the results with macOS (``tests/crossplatform``). Changes to
documentation or to ``profiles/`` alone start no build. The package
``mergehdr-windows-x64`` (Actions, workflow "mergehdr Windows", latest run) holds
``bin/mergehdr.exe`` and ``bin/mergehdrcore.exe`` with their DLLs, ``profiles/`` and the HDR-VDP
data in ``hdrvdp3/``. Unzip it anywhere and run ``bin\mergehdr.exe``.

To build it yourself, install MSYS2, add the packages listed in
``.github/workflows/mergehdr-windows.yml`` in the UCRT64 shell, and configure with
``-DCMAKE_C_STANDARD=17`` (GCC 15 and later default to C23, which rejects the old-style
declarations in the matlabPyrTools C files).

Compared with macOS, the HDR tools (evalglare, perceptual maps, view visibility, rotate, crop)
give the same pixels and numbers. In ``evalglare -d`` the direction of a glare source whose
centroid lies exactly on a pixel boundary can move by one pixel; the totals are identical. RAW
merges agree to about 1e-6 in mean luminance and 0.1 % in 32 x 32-pixel areas, while some single
pixels at edges differ after demosaicing. Paths with non-ASCII characters have not been tested
on Windows yet.

Notes
-----

- ``--xyzcam`` can be passed explicitly.
- If ``--xyzcam`` is omitted, ``mergehdr`` reads the matrix from the first RAW
  file natively through LibRaw.
- Build directories are local artifacts and are ignored by git.
- RAW levels, default with a camera profile: the profile ``black`` and ``white``
  (white counted above black) are used for every exposure, exactly as
  linearhdr's ``rawconvert -k BLACK -S WHITE``. LibRaw receives the black as
  ``user_black`` (it keeps its per-channel residual, as rawconvert does) and
  values are clipped at the white. LibRaw's own per-frame levels are only
  checked: they are written to the header (``RAW_DECODER_LEVELS``), and a
  warning (also ``RAW_LEVEL_WARNINGS``) is printed when LibRaw's black differs
  from the profile black by more than 4 counts, or when black or white differ
  between frames (mixed ISO or RAW bit depth). Such brackets need levels
  measured for each ISO or bit depth.
- Without a profile black, each frame's LibRaw black and white are moved to a
  common full-scale encoding, as rawconvert without ``-k``/``-S`` scales each
  frame to its own maximum. Camera photometric calibration must be checked when
  changing the RAW level workflow.
- ``tools/compare_rawconvert_levels.cpp`` checks the fixed-level decode against
  rawconvert pixel by pixel on real RAW files (build line in the file).
- ``shadowband`` merges the RAW brackets without the fisheye reprojection and with
  the profile crop enlarged by ``--margin``; the one equisolid to equidistant
  reprojection runs after alignment and the margin crop, as pylinearhdr intends.
  pylinearhdr 0.2.1 itself reprojects twice when its profile has ``fisheye = True``
  (the merge already runs ``raytools solid2ang``): use it with ``fisheye = False``
  and a crop enlarged by the margin.

Acknowledgements
----------------

This project draws on ideas and source work from:

- ``linearhdr`` by Stephen Wasilewski
  https://github.com/stephanwaz/linearhdr
- ``hdrmerge`` by Wenzel Jakob
  https://github.com/wjakob/hdrmerge
- ``LibRaw`` by LibRaw LLC
  https://www.libraw.org/
- ``NLopt`` by Steven G. Johnson and collaborators
  https://nlopt.readthedocs.io/

License notes
-------------

- This repository keeps the GPL and LGPL license texts in ``COPYING`` and
  ``COPYING.LESSER``.
- ``dht_demosaic_linearhdr.cpp`` carries its own copyright and license notice
  in the file header and should be kept with that notice intact.
- ``third_party/nlopt_slsqp/`` keeps the original NLopt copyright headers and
  README/COPYRIGHT files for the vendored SLSQP implementation.
- ``THIRD_PARTY_NOTICES.rst`` summarizes the bundled and referenced external
  components used in this repository.
