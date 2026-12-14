// Read committed UI state only. Do not invoke request builders here: some
// persist presets, create output folders or launch workers.
hdrspace::help::Route currentWorkflow() const {
    using hdrspace::help::Stage;
    hdrspace::help::Route r;
    const int index = railItemForActivePlane();
    r.tool = index >= 0 ? hdrspaceRail_.at(index).name : "Settings";
    auto field = [&](std::string key, std::string value) { r.field(std::move(key), std::move(value)); };
    auto choice = [](const ComboBox *c) -> std::string {
        if (!c || size_t(c->selected_index()) >= c->items().size())
            return {};
        return c->items()[c->selected_index()];
    };
    auto value = [](const TextBox *b, std::string fallback = "") -> std::string {
        const auto s = b ? normalizedTextBoxValue(b->value()) : std::string{};
        return s.empty() ? fallback : s;
    };
    auto file = [&](const TextBox *box, std::string fallback = "None") {
        auto name = value(box);
        return name.empty() ? fallback : fs::path(name).filename().string();
    };
    auto on = [](const CheckBox *b) { return b && b->checked(); };
    auto flag = [&](std::string label, const CheckBox *b) { field(label, on(b) ? "On" : "Off"); };
    auto route = [&](Stage input, Stage a, Stage b, Stage output, int fork, Stage other) {
        r.steps = {input, a, b, output};
        r.fork = fork;
        r.alternative = other;
    };
    if (activeRightPlane_ == RightPlane::ImageViewer)
        r.tool = viewer_->cropInspectorOpen() ? "Crop & Projection" : "Viewer";
    const auto projection =
        (r.tool == "Crop & Projection" || r.tool == "Glare") ? viewer_->currentProjectionLabel() : std::string{};
    const auto crop =
        (r.tool == "Crop & Projection" || r.tool == "Merge HDR") ? currentViewerCropString() : std::string{};
    const bool loaded = bool(viewer_->currentImage());
    const Stage image{
        "Source HDR",
        "Use the open image. The display exposure and false colours are separate from the source samples."};
    if (r.tool == "Viewer") {
        const auto d = viewer_->workflowDisplay();
        const auto t = viewer_->tonemap();
        const bool fc = t == tev::ETonemap::FalseColor;
        const std::string transform = fc                          ? (d.logarithmic ? "Log scale" : "Linear scale")
                                      : t == tev::ETonemap::Gamma ? std::format("Gamma {:.3g}", viewer_->gamma())
                                      : t == tev::ETonemap::Reinhard         ? "Reinhard"
                                      : t == tev::ETonemap::PositiveNegative ? "Signed"
                                                                             : "sRGB";
        const double mid = d.mid           ? d.mid
                           : d.logarithmic ? std::sqrt(double(d.low) * d.high)
                                           : (double(d.low) + d.high) / 2;
        const std::string limits = std::format("{:.4g}  /  {:.4g}  /  {:.4g}", d.low, mid, d.high);
        field("Display", transform);
        field(fc ? "Min / Mid / Max" : "Exposure", fc ? limits : std::format("{:+.2f} EV", viewer_->exposure()));
        field(fc ? "Palette" : "Pixel values", fc ? d.palette : viewer_->sourceColorCaption());
        field("Group", d.group);
        field("Offset", std::format("{:.4g}", viewer_->offset()));
        if (fc) {
            field("Exposure", std::format("{:+.2f} EV", viewer_->exposure()));
            field("Midpoint", d.mid ? "Manual" : d.logarithmic ? "Geometric mean" : "Arithmetic mean");
            field("Legend", d.legend ? "Shown" : "Hidden");
            if (d.legend) {
                field("Ticks", d.ticks);
                if (d.logarithmic)
                    field("Spacing", d.base);
                if (d.ticks == "Manual")
                    field("Values", d.manual);
            }
        }
        route({"Channels", "Read the selected channel group. Pixel readout units follow the file interpretation."},
              {"Exposure",
               std::format("Adjust the display by {:+.3g} EV with offset {:.4g}. Source values stay intact.",
                           viewer_->exposure(), viewer_->offset())},
              {transform, fc ? std::string("Min, middle and max: ") + limits + ". " +
                                   (d.mid           ? "Your midpoint sits at the centre."
                                    : d.logarithmic ? "Equal ratios get equal spacing."
                                                    : "Equal differences get equal spacing.")
                             : "Apply the selected display curve to the adjusted samples."},
              {fc && d.legend ? "Image + legend" : "Display",
               fc ? "Map display intensity to the palette. Tick labels only change the legend."
                  : "Show the result on screen. The underlying HDR remains available for analysis."},
              2,
              fc ? Stage{"sRGB", "Switch to sRGB for a photographic display without the colour scale."}
                 : Stage{"False colour",
                         "Map intensity to a colour scale. Use Legend to see the values at each colour."});
    } else if (r.tool == "Tonemapping") {
        using P = native::EPfsToneMappingProvider;
        const auto provider = selectedToneMappingProvider();
        const auto &spec = native::pfsToneMappingProviderSpec(provider);
        const auto op = operatorCaption(spec);
        field("Operator", op);
        if (provider == P::NativeInteractive) {
            field("Adaptation", choice(toneMappingModeCombo_));
            field("Output", choice(toneMappingOutputCombo_));
            field("Input", choice(toneMappingInputCombo_));
            field("Projection", choice(toneMappingProjectionCombo_));
            field("Display", choice(toneMappingDisplayProfileCombo_));
            field("Grey", value(toneMappingTargetGreyBox_));
            field("Scale", value(toneMappingLuminanceScaleBox_));
            field("Headroom", value(toneMappingHighlightHeadroomBox_));
            field("Bright / dark", value(toneMappingBrightTauBox_) + " / " + value(toneMappingDarkTauBox_));
            flag("Protect highlights", toneMappingProtectHighlightsCheck_);
            flag("Geometry", toneMappingUseDisplayGeometryCheck_);
            flag("Reference white", toneMappingApplyReferenceWhiteCheck_);
            field("Peak nits", value(toneMappingPeakNitsBox_));
            field("White", value(toneMappingReferenceWhiteBox_));
            field("Viewing distance", value(toneMappingViewingDistanceBox_));
            field("PPI", value(toneMappingDisplayPpiBox_));
            route(image, {"Luminance", "Sample luminance using the input interpretation and projection."},
                  {op, "Set exposure from the adaptation region. Display geometry and highlight protection shape "
                       "the preview."},
                  {"Preview", "The interactive view uses the selected display response."}, 2,
                  {"External TMO", "Other operators process the file through pfstools or Radiance pcond."});
        } else {
            const bool ward = provider == P::Ward97;
            const auto width =
                toneMappingPfsForceFull_ ? std::string("Full") : value(toneMappingPfsPreviewWidthBox_, "Full");
            const bool resize = tev::toLower(width) != "full";
            field("Preview width", width);
            field("Engine", ward ? "Radiance" : "pfstools");
            if (!ward)
                flag("Absolute HDR", toneMappingPfsRadianceAbsoluteCheck_);
            std::string gamma;
            for (size_t i = 0; i < spec.parameters.size() && i < toneMappingPfsParameterBoxes_.size(); ++i) {
                auto &p = spec.parameters[i];
                auto v = value(toneMappingPfsParameterBoxes_[i]);
                field(p.label, v.empty() ? p.defaultValue : v);
                if (p.option == "@post-gamma")
                    gamma = v.empty() ? p.defaultValue : v;
            }
            for (size_t i = 0; i < spec.toggles.size() && i < toneMappingPfsToggleChecks_.size(); ++i)
                flag(spec.toggles[i].label, toneMappingPfsToggleChecks_[i]);
            route({ward ? "HDR" : "pfsin",
                   ward ? "Read the Radiance image for pcond."
                        : "Decode the file. Absolute mode passes --radiance for HDR and PIC inputs."},
                  {resize ? (ward ? "pfilt" : "pfssize") : "Full size",
                   resize ? "Resize the preview to width " + width + ". Full rendering skips this reduction."
                          : "Use the original resolution."},
                  {op, "Run " + spec.executable +
                           " with the selected parameters. Expand Settings below for the current values."},
                  {gamma.empty() ? "Output" : "Gamma " + gamma,
                   gamma.empty() ? "Write the mapped result."
                                 : "Apply post gamma after mapping, then encode the preview or rendered image."},
                  2,
                  {"Gaze-based",
                   "The native operator uses an interactive adaptation region instead of an external command."});
        }
    } else if (r.tool == "Merge HDR") {
        const bool jpeg = mergeInputsAreJpeg(), dual = !jpeg && selectedProfileIsDualFisheye_;
        const auto args = value(extraArgsBox_);
        std::istringstream tokens(args);
        bool first = false, extraGrid = false, unknown = false;
        for (std::string a; tokens >> a;) {
            if (a == "--demosaic-first")
                first = true;
            else if (a == "--rawgrid")
                extraGrid = true;
            else
                unknown = true;
        }
        const bool grid = !jpeg && (on(rawgridBox_) || extraGrid);
        const bool dht = selectedDemosaic() == "dht", useNeighborhood = selectedMergeWeight() == "neighborhood";
        const bool invalid = first && (jpeg || grid || !dht || !useNeighborhood);
        const std::string weight = useNeighborhood ? "Neighborhood" : "Pixel", demosaic = dht ? "DHT" : "AHD";
        const std::string fmt = dual ? "HDR" : mergeFormatLabel();
        const bool single = !jpeg && helpSingleProjection_;
        const bool vignette = !jpeg && helpVignette_;
        const bool fish = !grid && on(fisheyeBox_);
        const std::string bounds = dual ? "" : value(cropBox_, crop);
        field("Input", jpeg ? "JPEG / TIFF" : grid ? "RAW grid" : inputFiles_.empty() ? "RAW setup" : "RAW");
        field(jpeg ? "Response" : "Weight", jpeg ? choice(jpegResponseCombo_) : weight);
        field("Output", dual ? "Two HDR views" : fmt + " · " + (grid ? "RAW" : selectedColorspace()));
        const Stage output{dual              ? "Dual views"
                           : single          ? "Project + " + fmt
                           : fish            ? "Fisheye + " + fmt
                           : !bounds.empty() ? "Crop + " + fmt
                                             : fmt,
                           std::string(dual             ? "Calibrate two lens views. "
                                       : bounds.empty() ? ""
                                                        : "Crop. ") +
                               (single ? "Apply calibrated projection. "
                                : fish ? "Reproject to equidistant. "
                                       : "") +
                               (vignette ? "Correct vignetting. " : "") +
                               (grid           ? "Keep the sensor grid without a colour transform."
                                : fmt == "EXR" ? "Write EXR with the luminance scale (×179)."
                                               : "Write the merged Radiance picture.")};
        if (jpeg) {
            const bool preset = on(jpegHdrgenBox_);
            field("HDRgen", preset ? "On" : "Off");
            field("Limits", preset ? "HDRgen" : choice(jpegLimitsCombo_));
            field("Adjust exposure", preset || on(jpegExposureAdjustBox_) ? "On" : "Off");
            field("Clean pixels", preset || on(jpegCleanBox_) ? "On" : "Off");
            field("Decode", preset || on(jpegDecodeBox_) ? "HDRgen" : "Standard");
            field("EXIF", preset || on(jpegExifTimeBox_) ? "ExposureTime" : "Default");
            if (jpegResponseCombo_->selected_index() == 2)
                field("Curve", file(jpegResponseFileBox_));
            flag("Save response", jpegSaveResponseBox_);
            route({"JPEG / TIFF", "Decode the bracket as colour images. No sensor demosaicing is needed."},
                  {choice(jpegResponseCombo_),
                   "Use the fitted curve, sRGB transfer or supplied response file to linearise the bracket."},
                  {"RGB merge", "Combine linear samples using the selected limits and exposure settings."}, output,
                  1,
                  jpegResponseCombo_->selected_index() == 1
                      ? Stage{"Fit curve", "Estimate the camera response from the bracket."}
                      : Stage{"sRGB", "Use the standard sRGB transfer instead of fitting a curve."});
        } else {
            field("Demosaic", grid ? "Bypassed" : demosaic);
            field("Order", invalid ? "Invalid" : first ? "Demosaic first" : "Merge first");
            flag("Bloom prevent", bloomPreventBox_);
            field("Profile", selectedProfileName());
            field("Black", value(blackBox_));
            field("White", value(whiteBox_));
            field("Saturation", value(saturationBox_));
            field("Multipliers", value(rawMultipliersBox_));
            Stage raw{
                "RAW bracket",
                "Decode the exposures using the camera profile, black level, white level and sensor multipliers."};
            Stage merge{weight + " merge",
                        useNeighborhood ? "Weight the exposures using neighbouring samples. Bloom prevent initially selects "
                               "Neighborhood and DHT."
                             : "Weight each sensor position across the bracket before interpolating colour."};
            Stage interp{demosaic + " demosaic", "Demosaic the merged sensor grid using " + demosaic +
                                                     ". Bloom prevent alone keeps merge first."};
            if (first && !invalid)
                route(raw, {"DHT per frame", "Interpolate each exposure separately before combining RGB values."},
                      {"RGB merge", "Merge the DHT frames with Neighborhood weighting."}, output, 1,
                      {"Merge then DHT", "Remove --demosaic-first to merge sensor samples before DHT."});

            else if (grid)
                route(raw, merge,
                      {"Raw grid", "Bypass demosaicing. The CLI forces RAW colour and skips fisheye correction."},
                      output, 2, {demosaic, "Turn off Raw grid to interpolate the merged samples."});
            else
                route(raw, merge, interp, output, 2,
                      {dht ? "AHD" : "DHT",
                       "Switch the interpolation method. Only DHT with Neighborhood supports --demosaic-first."});
            if (inputFiles_.empty())
                r.warning = "No bracket selected. Showing the RAW settings.";
            else if (std::any_of(inputFiles_.begin(), inputFiles_.end(),
                                 [](const auto &f) { return isJpegPath(f); }))
                r.warning = "Mixed input types. Choose one bracket format.";
        }
        field("Frames", std::to_string(inputFiles_.size()));
        field("Crop", bounds.empty() ? "None" : bounds);
        field("Projection", dual ? "Dual" : single ? "Calibrated" : fish ? "Fisheye" : "Unchanged");
        field("ND", value(ndBox_));
        field("Scale", value(scaleBox_));
        field("XYZCAM", value(xyzcamBox_, "Default"));
        if (first && !invalid)
            r.rejoin = 3;
        if (!jpeg)
            field("Vignetting", vignette ? "Profile" : "Off");
        if (!args.empty())
            field("Extra arguments", args);
        if (unknown)
            r.warning = "Extra arguments may override this diagram. Check the command.";
        if (on(fisheyeBox_) && bounds.empty())
            r.warning = "Fisheye correction needs a crop.";
        if (single && fish)
            r.warning = "The calibrated profile needs Fisheye correction off.";
        if (invalid || (jpeg && extraGrid) || (grid && (dual || single))) {
            r.warning = first ? "Demosaic first needs RAW, DHT and Neighborhood with Raw grid off."
                              : "Raw grid conflicts with this input.";
            r.steps[3] = {"Blocked", r.warning};
        }
    } else if (r.tool == "Calibrate") {
        if (activeLeftSection_ == LeftSection::Shutter) {
            field("Fit", "Shutter");
            field("Channel", choice(shutterChannelCombo_));
            field("Sequences", std::to_string(splitLines(shutterSequencesArea_->text()).size()));
            field("Crops", std::to_string(splitLines(shutterCropsArea_->text()).size()));
            field("Profile", selectedProfileName());
            route({"Sequences", "Read the exposure sequences with the selected camera profile."},
                  {"Sample crops", "Sample each crop on the selected channel."},
                  {"Shutter fit", "Fit the shutter correction from exposure and signal."},
                  {"shutterc", "Use this value for aperture calibration or merging."}, 2,
                  {"Aperture fit",
                   "Aperture calibration uses a shutter correction and the first sequence as its reference."});
        } else if (activeLeftSection_ == LeftSection::Aperture) {
            field("Fit", "Aperture");
            field("Shutter", value(apertureShuttercBox_, "Not set"));
            field("Crop", value(apertureCropBox_, "Missing"));
            field("Sequences", std::to_string(splitLines(apertureSequencesArea_->text()).size()));
            field("Profile", selectedProfileName());
            if (value(apertureShuttercBox_).empty())
                r.warning = "No explicit shutter correction supplied.";
            route({"Sequences", "Use the first sequence as the reference aperture."},
                  {"Crop", "Measure the same area in each sequence."},
                  {"Aperture fit", "Account for shutter timing when comparing the measured aperture responses."},
                  {"Correction pairs", "Use the reported aperture pairs with the camera profile."}, 2,
                  {"Shutter fit", "First estimate shutterc from a shutter sequence."});
        } else {
            field("Fit", "Color");
            field("Reference", choice(refColorCombo_));
            field("Minimizer", choice(minimizerCombo_));
            field("Reference HDR", file(refFileBox_));
            field("Camera HDR", file(testFileBox_));
            field("Ref cells", file(refCellsBox_, "Default"));
            field("Camera cells", file(testCellsBox_, "Default"));
            field("XYZCAM", value(colorXyzcamBox_, "Default"));
            route({"Chart pair", "Match the reference and camera pictures of the same chart."},
                  {"Chart cells", "Read the corresponding patches from the two cell definitions."},
                  {choice(minimizerCombo_) + " fit",
                   "Fit the camera transform using the selected reference space and error metric."},
                  {"XYZCAM", "Inspect the fit and copy the matrix for the camera profile."}, 1,
                  {"Cell files",
                   "Supply separate reference and camera coordinates when the charts do not line up."});
        }
    } else if (r.tool == "Crop & Projection") {
        const auto d = viewer_->workflowDisplay();
        field("Source", projection);
        field("Crop", crop.empty() ? "No selection" : crop);
        field("Target", d.target);
        field("Conversion", d.canProject ? "Available" : "Unavailable");
        if (d.canProject)
            route(image, {"Square image", "Conversion uses the saved square equisolid picture."},
                  {"Reproject", "Resample equisolid directions onto an equidistant grid."},
                  {"Equidistant", "Save the converted image as a new HDR."}, 2,
                  {"Crop only", "Cropping changes the image bounds without resampling the lens projection."});
        else
            route(image, {"Select area", "Choose bounds with the crop handles or pixel fields."},
                  {crop.empty() ? "Set bounds" : "Crop",
                   "Keep the selected rectangle. Cropping alone does not convert the projection."},
                  {"Save HDR",
                   "Save the crop. Projection conversion is a separate action on a saved square picture."},
                  2,
                  {"Reproject", "Conversion is available for a saved, cropped square equisolid image with "
                                "Equidistant selected."});
    } else if (r.tool == "Blur") {
        const auto mode = currentBlurMode();
        const bool gaussian = mode == BlurRunMode::PhysicalSizeGaussian,
                   colour = mode == BlurRunMode::HumanVisionDklColorExperimental;
        field("Filter", gaussian ? "Gaussian" : colour ? "Vision · DKL" : "Vision · achromatic");
        field(gaussian ? "Pixel size (mm)" : "Projection",
              gaussian ? value(blurMmPerPixelBox_, "Not set") : choice(blurProjectionCombo_));
        field(gaussian ? "FWHM (mm)" : "PPD X / Y",
              gaussian ? value(blurFwhmBox_, "Not set")
                       : value(blurPpdXBox_, "Auto") + " / " + value(blurPpdYBox_, "Auto"));
        if (gaussian)
            field("Projection", choice(blurProjectionCombo_));
        field("Threshold", value(blurThresholdBox_, "Not set"));
        flag("Highlight", blurHighlightCheck_);
        field("Output", file(blurOutputBox_));
        route(
            image,
            gaussian ? Stage{"Pixel sigma", "Convert physical FWHM to pixels using the pixel size, then divide by "
                                            "2.3548 to get sigma."}
                     : Stage{"Angular scale", "Use the projection and angular sampling to set the vision filter."},
            gaussian ? Stage{"Gaussian", "Convolve the image with a Gaussian kernel using reflected boundaries."}
            : colour ? Stage{"DKL colour", "Apply the experimental vision filter to opponent colour signals."}
                     : Stage{"Achromatic", "Apply the achromatic human vision filter."},
            {"Blurred HDR", "Write the blurred samples. The threshold is for source metrics and highlighting."}, 2,
            gaussian ? Stage{"Vision model",
                             "The vision filters use angular sampling rather than a physical blur width."}
                     : Stage{"Gaussian", "Physical blur uses pixel size and a target FWHM."});
    } else if (r.tool == "Glare") {
        const bool task = !value(glareTaskAngleBox_).empty(), mask = !value(glareMaskBox_).empty();
        const bool zone = !value(glareZone1Box_).empty() || !value(glareZone2Box_).empty(),
                   split = !on(glareDisableSplitCheck_);
        double cutoff = 0;
        const auto input = value(glareThresholdBox_, task ? "5" : "2000");
        const bool valid = tryParseFloating(input, cutoff) && cutoff > 0;
        const std::string threshold = input + (cutoff > 100 ? " cd/m²" : task ? " × task" : " × mean");
        field("Threshold", threshold);
        field("Region", mask ? "Mask" : zone ? "Zones" : "Full view");
        field("Split", split ? value(glareSplitLimitBox_, "50000") : "Off");
        field("Mode", choice(glareModeCombo_));
        field("Radius", value(glareRadiusBox_, "11.46"));
        field("Band", value(glareBandBox_));
        field("Cut view", choice(glareCutViewCombo_));
        field("Task angle", value(glareTaskAngleBox_, "Off"));
        if (task) {
            field("Task centre", value(glareTaskXBox_) + " / " + value(glareTaskYBox_));
            flag("Task colour", glareTaskColorCheck_);
        }
        if (mask)
            field("Mask", file(glareMaskBox_));
        if (zone) {
            field("Zone centre", value(glareZoneXBox_) + " / " + value(glareZoneYBox_));
            field("Angles", value(glareZone1Box_) + " / " + value(glareZone2Box_));
        }
        flag("Local only", glareLocalOnlyCheck_);
        flag("Eqv. luminance", glareEqvLuminanceCheck_);
        flag("Force", glareForceCheck_);
        field("DGP", choice(glareDgpCombo_));
        field("Illuminance", choice(glareEvCombo_));
        field("Background", choice(glareBackgroundCombo_));
        field("Sort", glareOrderByLux_ ? "Most lux" : "Brightest");
        route({on(glareEqvLuminanceCheck_) ? "Eqv. luminance" : "Luminance",
               "Read the view and derive the luminance field. Force bypasses the normal input geometry check."},
              {task ? "Task threshold" : "Threshold",
               "Detect candidates above " + threshold + ". Values up to 100 multiply the task or mean luminance."},
              {split ? "Group + split" : "Group sources",
               split ? "Group nearby pixels, then split bright peaks at the selected limit."
                     : "Keep connected sources together without peak splitting."},
              {mask   ? "Mask report"
               : zone ? "Zone report"
                      : "Glare metrics",
               "Evaluate the selected view and report sources. Sorting by brightness or lux changes only the "
               "table."},
              2,
              split ? Stage{"No split", "Disable splitting to keep bright peaks within their parent source."}
                    : Stage{"Split peaks", "Separate peaks above the split limit."});
        if (!valid)
            r.warning = "A positive threshold is required.";
        if (mask && zone)
            r.warning = "Choose a mask or zones, not both.";
        else if (!mask && !zone && on(glareLocalOnlyCheck_))
            r.warning = "Local only needs a mask or zone.";
        else if (loaded && !on(glareForceCheck_) && projection != "equidistant")
            r.warning = "The normal input is a square equidistant HDR.";
    } else if (r.tool == "Statistics") {
        const bool circle = imageStatsRegionTypeCombo_ && imageStatsRegionTypeCombo_->selected_index() == 1;
        const bool ranked = imageStatsModeCombo_ && imageStatsModeCombo_->selected_index() == 3;
        field("Region", choice(imageStatsRegionTypeCombo_));
        field("Profile", imageStatsModeLabel());
        field("Values", imageStatsValueLabel());
        field("Axis", imageStatsAxisLabel());
        field("Graph", imageStatsGraphLabel());
        if (circle) {
            field("Centre", value(imageStatsCircleXBox_) + " / " + value(imageStatsCircleYBox_));
            field("Radius", value(imageStatsCircleRadiusBox_));
        } else if (loaded) {
            auto b = viewer_->imageCanvas()->statisticsRegionInImageCoords();
            if (b.isValid())
                field("ROI", std::format("{} × {} at {}, {}", b.size().x(), b.size().y(), b.min.x(), b.min.y()));
        }
        route({circle ? "Circle" : "Rectangle",
               circle ? "Sample within the selected angular radius around the centre."
                      : "Use the active rectangle, crop or full image."},
              {imageStatsValueLabel(), "Extract the selected values from pixels inside the region."},
              {imageStatsModeLabel(),
               ranked ? "Sort samples in descending order and accumulate them by pixel count or solid angle."
                      : "Aggregate the selected rows or columns to produce a spatial profile."},
              {"Graph + CSV",
               "Graph style controls the drawing. The data table and region export are separate outputs."},
              2,
              ranked ? Stage{"Spatial profile", "Keep row or column positions instead of sorting pixels."}
                     : Stage{"Ranked", "Sort by value to inspect the distribution across the region."});
    } else if (r.tool == "View Visibility") {
        bool colour = on(viewVisibilityColourCheck_), mask = !value(viewVisibilityMaskBox_).empty();
        field("Sampling",
              on(viewVisibilityPpdFromViewCheck_) ? "From VIEW" : value(viewVisibilityPpdBox_, "30") + " px/°");
        field("Analysis", colour ? "HDR-VDP + colour" : "HDR-VDP");
        field("Map", choice(viewVisibilityResultMapCombo_));
        field("Reference", file(viewVisibilityReferenceBox_));
        field("Test", file(viewVisibilityTestBox_));
        field("Mask", file(viewVisibilityMaskBox_));
        field("Input", choice(viewVisibilityInputColorCombo_));
        field("Detail", choice(viewVisibilityDetailCombo_));
        field("Display metric", choice(viewVisibilityMetricCombo_));
        field("Sensitivity", value(viewVisibilitySensitivityBox_, "−1"));
        field("Spectrum", file(viewVisibilitySpectralBox_, "Default"));
        field("Cones", choice(viewVisibilityConesCombo_));
        field("Primaries", choice(viewVisibilityPrimariesCombo_));
        field("XYZ", choice(viewVisibilityXyzCombo_));
        if (!mask)
            r.warning = "A white mask HDR is required to compute visibility.";
        route(
            {"Reference + test", "Compare corresponding pixels in the aligned reference and test images."},
            {"Mask + PPD",
             on(viewVisibilityPpdFromViewCheck_)
                 ? "Measure PPD from the perspective reference VIEW at the white mask centre."
                 : "Use the white mask with the selected pixels per degree, colour interpretation and spectrum."},
            {colour ? "VDP + colour" : "HDR-VDP",
             colour ? "Calculate the visibility measures and additional ColorVideoVDP metrics."
                    : "Evaluate the visibility of differences at the specified viewing conditions."},
            {"Result maps", "The selected result map and display metric control inspection of the comparison."}, 2,
            colour ? Stage{"HDR-VDP only", "Turn off colour metrics to skip the additional colour analysis."}
                   : Stage{"Add colour", "Enable colour metrics to include ColorVideoVDP."});
    } else if (r.tool == "View Volume") {
        const bool pair = !value(imageVosExteriorReferenceBox_).empty();
        field("Input", pair ? "Paired views" : "Single view");
        field("Window (m)", value(imageVosWindowDistanceBox_, "Filename / default"));
        field("Depth", "DA3 Metric");
        field("Exterior", file(imageVosExteriorReferenceBox_));
        field("Projection", "Auto");
        route({pair ? "Interior + exterior" : "Interior HDR",
               pair ? "Use registered interior and unobstructed exterior images."
                    : "Use one image. A distance in the filename is used when available unless you supply one."},
              {"SAM3 masks", "Identify buildings and greenery using separate candidate policies."},
              {"DA3 Metric", "Combine metric depth and category masks with the window distance."},
              {pair ? "Paired VOS" : "Image VOS",
               pair ? "Keep both depth results and report paired error and category VOS."
                    : "Inspect building and greenery VOS with radial depth."},
              3,
              pair ? Stage{"Single view", "Clear the exterior reference to calculate one view."}
                   : Stage{"Paired VOS",
                           "Supply an aligned exterior reference to calculate both views and compare them."});
    } else if (r.tool == "Perceptual maps") {
        const auto &info = perceptualMapInfo(perceptualKind_);
        const bool eq = perceptualKind_ == 6;
        field("Response", info.name);
        field("Scale", perceptualLog_ ? "Log" : "Linear");
        field("Palette", perceptualFalseColor_ ? "False colour" : "Grey");
        field("Display", !viewer_->perceptualMapShown() ? "Original" : perceptualSplit_ ? "Split" : "Map");
        field("Input", viewer_->sourceColorCaption());
        if (!eq) {
            field("PPD", value(perceptualPpdBox_));
            field("Sensitivity", value(perceptualSensitivityBox_, "−1"));
            field("Cones", choice(perceptualConesCombo_));
            field("Primaries", choice(perceptualPrimariesCombo_));
            field("XYZ", choice(perceptualXyzCombo_));
            field("Spectrum", file(perceptualEmissionBox_, "Default"));
        }
        route({"Source colour", "Use the file interpretation or assigned colour space."},
              eq ? Stage{"Colour model",
                         "Equivalent luminance is derived from colour. It bypasses angular sampling."}
                 : Stage{"Eye model",
                         "Use viewing resolution, optics and spectral sensitivity to model the observer."},
              {info.name, info.description},
              {perceptualFalseColor_ ? "False colour" : "Grey",
               "The palette, scale and split affect the display. Saved map values remain linear."},
              1,
              eq ? Stage{"Eye model", "The other maps use angular sampling and visual response settings."}
                 : Stage{"Colour only", "Equivalent luminance uses input colour without the PPD model."});
        if (eq && viewer_->sourceColorKind() == 4)
            r.warning = "Equivalent luminance needs a colour picture.";
    } else if (r.tool == "AI Segmentation") {
        const bool text = !currentAiPromptText().empty(), points = !glareAiPositivePoints_.empty();
        const auto selected = std::count_if(glareAiCandidates_.begin(), glareAiCandidates_.end(),
                                            [](const auto &c) { return c.selected; });
        field("Prompt", text ? (points ? "Text + points" : "Text") : points ? "Points" : "None");
        field("Mask fit", choice(glareAiFitCombo_));
        field("Selected", std::format("{} / {}", selected, glareAiCandidates_.size()));
        field("Text", currentAiPromptText().empty() ? "None" : currentAiPromptText());
        field("Positive / negative",
              std::format("{} / {}", glareAiPositivePoints_.size(), glareAiNegativePoints_.size()));
        field("Detail", choice(glareAiQualityCombo_));
        field("Preview", choice(aiSegOverlayModeCombo_));
        field("Glare mask", file(glareMaskBox_));
        route({text ? "Text prompt" : "Point prompts",
               "Use text or a positive point. Negative points can exclude unwanted regions."},
              {"SAM3", "Generate candidate masks from the image and prompts using the selected detail and fit."},
              {"Review", "Select candidates to include. Mask and segment overlays are display choices."},
              {"Glare mask",
               "Replace, add to or subtract from the existing mask. Subtraction requires an existing mask."},
              3, {"Export HDR", "Export a mask separately without applying it to Glare."});
        if (text && points)
            r.steps[0].name = "Text + points";
        if (!text && !points)
            r.warning = "Start with text or a positive point.";
    } else if (r.tool == "Create View") {
        const bool fast = on(createViewRenderFastDirectCheck_), convert = on(createViewRenderConvertRgbeCheck_),
                   half = on(createViewRenderPfiltCheck_);
        field("Render", fast ? "Fast direct" : "Overture + final");
        field("Pixels", value(createViewRenderWidthBox_, "–") + " × " + value(createViewRenderHeightBox_, "–"));
        field("Output", half ? "HDR + half size" : "HDR");
        field("Room", file(createViewRoomBox_));
        field("View", file(createViewViewBox_));
        field("Environment", file(createViewEnvironmentBox_));
        flag("ra_rgbe", createViewRenderConvertRgbeCheck_);
        flag("pfilt", createViewRenderPfiltCheck_);
        field("Filename", file(createViewRenderOutputBox_));
        field("Canvas", createViewCanvasTab_ == 0   ? "3D"
                        : createViewCanvasTab_ == 1 ? "Top"
                        : createViewCanvasTab_ == 2 ? "Preview"
                                                    : "HDR");
#ifdef _WIN32
        const std::string renderer = "rpict";
#else
        const std::string renderer = "rxpiece";
#endif
        if (createViewCanvasTab_ == 2) {
            r.settings[0].second = "Quick preview";
            r.settings[1].second = "1000 × 1000 request";
            r.settings[2].second = "Preview HDR";
            r.settings.resize(6);
            route({"oconv", "Compile the room and environment for the preview."},
                  {"vwrays", "Fit the view to the 1000 × 1000 preview request."},
                  {renderer, "Render the preview with direct lighting and no overture."},
                  {"ra_rgbe", "Convert the quick render to the preview HDR."}, 2,
                  {"Full render", "Run render uses the size, lighting and output options in the inspector."});
        } else
            route(
                {"oconv",
                 "Compile the scene with its materials and environment. vwrays determines the output dimensions."},
                {fast ? "Direct only" : "Overture",
                 fast ? "Skip the overture and request direct lighting only."
                      : "Prepare the ambient calculation before the final render."},
                {renderer,
                 "Render the configured view at the requested size. Preview is a separate quick render."},
                {convert ? (half ? "RGBE + pfilt" : "ra_rgbe")
                 : half  ? "pfilt"
                         : "HDR",
                 std::string(convert ? "Convert with ra_rgbe -r. " : "Keep the renderer output. ") +
                     (half ? "Then use pfilt to save an additional half-size HDR."
                           : "Save the full-size result.")},
                1,
                fast ? Stage{"Overture", "Turn off Fast direct for an overture and full lighting calculation."}
                     : Stage{"Direct only", "Fast direct skips the overture and indirect lighting."});
    } else {
        field("Panel", "Settings");
        field("Applies to", "Workspace");
        field("Help", "Read only");
        route({"Settings", "Inspect the workspace configuration."},
              {"Tools", "Check paths for external programs."},
              {"Preferences", "Adjust the application preferences."},
              {"Workspace", "Choose a tool to follow its workflow."}, 2,
              {"Shortcuts", "Open Shortcuts above to browse keyboard commands."});
    }
    return r;
}
// Exercised only by --gui-test. No files are opened or merged in the
// simulated bracket cases. Each check keeps the same map instance open.
void addWorkflowTestSteps(std::vector<GuiTestStep> &steps) {
    steps.push_back({"bloom", [this] {
                         activateRailItem(2);
                         setMergeExpertMode(true);
                         bloomPreventBox_->set_checked(true);
                         bloomPreventBox_->callback()(true);
                         auto r = currentWorkflow();
                         requireGuiTest(r.steps[1].name == "Neighborhood merge" &&
                                            r.steps[2].name == "DHT demosaic",
                                        "Bloom path");
                     }});
    steps.push_back({"first", [this] {
                         extraArgsBox_->set_value("--demosaic-first");
                         requireGuiTest(currentWorkflow().steps[1].name == "DHT per frame", "DHT ordering");
                     }});
    steps.push_back({"incompatible", [this] {
                         rawgridBox_->set_checked(true);
                         requireGuiTest(currentWorkflow().steps[3].name == "Blocked", "Raw grid conflict");
                     }});
    steps.push_back({"grid", [this] {
                         extraArgsBox_->set_value("");
                         requireGuiTest(currentWorkflow().steps[2].name == "Raw grid", "Raw grid bypass");
                     }});
    steps.push_back({"jpeg", [this] {
                         rawgridBox_->set_checked(false);
                         inputFiles_ = {"sample.jpg", "sample.tif"};
                         jpegResponseCombo_->set_selected_index(1);
                         syncMergeInputKind();
                         requireGuiTest(currentWorkflow().steps[2].name == "RGB merge", "JPEG branch");
                     }});
    steps.push_back({"shutter", [this] {
                         inputFiles_.clear();
                         syncMergeInputKind();
                         activateRailItem(3);
                         setActiveSection(LeftSection::Shutter);
                         refreshHdrspaceNavigation();
                         requireGuiTest(currentWorkflow().steps[2].name == "Shutter fit", "Calibration tab");
                     }});
    steps.push_back({"aperture", [this] {
                         setActiveSection(LeftSection::Aperture);
                         refreshHdrspaceNavigation();
                         requireGuiTest(currentWorkflow().steps[2].name == "Aperture fit", "Aperture tab");
                     }});
    steps.push_back({"dkl", [this] {
                         activateRailItem(5);
                         blurModeCombo_->set_selected_index(2);
                         requireGuiTest(currentWorkflow().steps[2].name == "DKL colour", "Blur mode");
                     }});
    steps.push_back({"glare-nosplit", [this] {
                         activateRailItem(6);
                         glareDisableSplitCheck_->set_checked(true);
                         requireGuiTest(currentWorkflow().steps[2].name == "Group sources", "Split flag");
                     }});
    steps.push_back({"ranked", [this] {
                         activateRailItem(7);
                         imageStatsModeCombo_->set_selected_index(3);
                         requireGuiTest(currentWorkflow().steps[2].name == "Ranked", "Ranked graph");
                     }});
    steps.push_back({"colour", [this] {
                         activateRailItem(8);
                         viewVisibilityColourCheck_->set_checked(true);
                         requireGuiTest(currentWorkflow().steps[2].name == "VDP + colour", "Colour metrics");
                     }});
    steps.push_back({"pair", [this] {
                         activateRailItem(9);
                         imageVosExteriorReferenceBox_->set_value("exterior.hdr");
                         requireGuiTest(currentWorkflow().steps[3].name == "Paired VOS", "Pair mode");
                     }});
    steps.push_back({"equivalent", [this] {
                         imageVosExteriorReferenceBox_->set_value("");
                         activateRailItem(10);
                         selectPerceptualMap(6);
                         requireGuiTest(currentWorkflow().steps[1].name == "Colour model", "Equivalent luminance");
                     }});
    steps.push_back({"direct", [this] {
                         activateRailItem(12);
                         createViewRenderFastDirectCheck_->set_checked(true);
                         requireGuiTest(currentWorkflow().steps[1].name == "Direct only", "Direct render");
                     }});
    steps.push_back({"ward", [this] {
                         activateRailItem(1);
                         selectToneMappingOperator(native::EPfsToneMappingProvider::Ward97);
                         requireGuiTest(currentWorkflow().steps[2].name == "Ward (1997)", "Ward operator");
                     }});
    steps.push_back({"gaze", [this] {
                         selectToneMappingOperator(native::EPfsToneMappingProvider::NativeInteractive);
                         requireGuiTest(currentWorkflow().steps[2].name == "Gaze-based", "Native tone mapping");
                     }});
    steps.push_back({"legend-live", [this] {
                         activateRailItem(0);
                         Button *legend = nullptr;
                         std::function<void(Widget *)> find = [&](Widget *w) {
                             if (!w->visible())
                                 return;
                             if (auto *b = dynamic_cast<Button *>(w); b && b->caption() == "Legend")
                                 legend = b;
                             for (auto *child : w->children())
                                 find(child);
                         };
                         find(viewer_);
                         requireGuiTest(legend != nullptr, "Legend not found");
                         const auto p = legend->absolute_position() + legend->size() / 2;
                         viewer_->mouse_button_event(p, 0, true, 0);
                         viewer_->mouse_button_event(p, 0, false, 0);
                         requireGuiTest(currentWorkflow().steps[3].name == "Image + legend", "Live legend");
                     }});
    steps.push_back({"detail", [this] {
                         const auto p = workflow_->absolute_position() + workflow_->testTarget(5);
                         viewer_->mouse_button_event(p, 0, true, 0);
                         viewer_->mouse_button_event(p, 0, false, 0);
                         requireGuiTest(workflow_->settingsVisible(), "Settings click");
                     }});
    steps.push_back({"alternative", [this] {
                         auto before = viewer_->tonemap();
                         const auto p = workflow_->absolute_position() + workflow_->testTarget(4);
                         viewer_->mouse_button_event(p, 0, true, 0);
                         viewer_->mouse_button_event(p, 0, false, 0);
                         requireGuiTest(workflow_->alternativeSelected() && viewer_->tonemap() == before,
                                        "Alternative is read-only");
                     }});
    steps.push_back({"collapse", [this] {
                         const auto p = workflow_->absolute_position() + workflow_->foldTarget();
                         viewer_->mouse_button_event(p, 0, true, 0);
                         viewer_->mouse_button_event(p, 0, false, 0);
                         requireGuiTest(workflow_->isCompact(), "Collapse action");
                     }});
    steps.push_back({"expand", [this] {
                         const auto p = workflow_->absolute_position() + workflow_->foldTarget();
                         viewer_->mouse_button_event(p, 0, true, 0);
                         viewer_->mouse_button_event(p, 0, false, 0);
                         requireGuiTest(!workflow_->isCompact(), "Expand action");
                     }});
    steps.push_back({"keys", [this] { viewer_->showHelpReference(0); }});
    steps.push_back({"about", [this] {
                         viewer_->toggleHelpWindow();
                         viewer_->showHelpReference(1);
                     }});
    steps.push_back({"back", [this] {
                         viewer_->toggleHelpWindow();
                         requireGuiTest(workflow_->visible(), "Reference return");
                     }});
    steps.push_back({"closed", [this] {
                         viewer_->toggleHelpWindow();
                         requireGuiTest(!workflow_->visible(), "Map close");
                     }});
}
