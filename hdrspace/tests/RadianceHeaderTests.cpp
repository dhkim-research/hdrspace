#include "TestHarness.h"

#include "hdrimage.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

std::string valueOf(const std::map<std::string, std::string>& values, const std::string& key) {
    const auto it = values.find(key);
    return it == values.end() ? std::string{"<none>"} : it->second;
}

const std::vector<std::string> kMergedHeader = {
    "#?RADIANCE",
    "pvalue -r -h -H -df -o -y 4 +x 2",
    "merged.hdr:",
    "\tLuminanceRGB= 0.21263901 0.71516868 0.07219232",
    "\tXYZCAM= 0.6 0 0 0 1 0 0 0 0.5",
    "\tEXPOSURE=4",
    "\tVIEW= -vta -vh 180 -vv 180",
    "\tbracket_H.hdr:",
    "\t\tCAPDATE= 2023:11:13 09:55:37",
    "\t\tXYZCAM= 1 0 0 0 1 0 0 0 1",
    "FORMAT=32-bit_rle_rgbe",
    "EXPOSURE=0.5",
};

HdrImage pictureWithHeader(const std::vector<std::string>& raw) {
    HdrImage image;
    image.width = 2;
    image.height = 4;
    image.rgb.assign(image.width * image.height * 3, 0.25f);
    image.magicLine = raw.front();
    image.rawHeaderLines = raw;
    image.headerLines = radianceParsedHeaderLines(raw);
    image.header = radianceDescribingValues(raw);
    return image;
}

}

TEST_CASE("header: a picture made from another keeps the copied headers indented") {
    const fs::path folder = fs::temp_directory_path() / "hdrspace-tests-header-copy";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const HdrImage source = pictureWithHeader(kMergedHeader);
    std::vector<std::string> lines = radianceCopiedHeaderLines(source);
    lines.push_back("MERGEHDR_BLUR_MODE= physical_size");
    const fs::path path = folder / "derived.hdr";
    writeRadianceHDR(path.string(), source, lines, false, true);
    const HdrImage derived = readRadianceHDR(path.string());

    CHECK_NEAR(hdrExposureProduct(derived), 0.5, 1e-12);
    CHECK(valueOf(derived.header, "XYZCAM") == "0.6 0 0 0 1 0 0 0 0.5");
    CHECK(valueOf(derived.header, "CAPDATE") == "<none>");
    CHECK(valueOf(derived.header, "VIEW") == "<none>");
    CHECK(valueOf(derived.header, "MERGEHDR_BLUR_MODE") == "physical_size");
    const std::vector<std::string> expected(kMergedHeader.begin(), kMergedHeader.begin() + 10);
    CHECK(std::vector<std::string>(derived.rawHeaderLines.begin(), derived.rawHeaderLines.begin() + 10) == expected);
    CHECK(std::count(derived.rawHeaderLines.begin(), derived.rawHeaderLines.end(), "FORMAT=32-bit_rle_rgbe") == 1);
    fs::remove_all(folder);
}

TEST_CASE("header: a changed parsed list is the header that counts") {
    HdrImage image = pictureWithHeader(kMergedHeader);
    CHECK(&radianceCurrentHeaderLines(image) == &image.rawHeaderLines);
    image.headerLines = radianceCopiedHeaderLines(image);
    image.headerLines.push_back("EXPOSURE=2");
    CHECK(&radianceCurrentHeaderLines(image) == &image.headerLines);
    CHECK_NEAR(hdrExposureProduct(image), 1.0, 1e-12);
}

TEST_CASE("header: only the picture's own lines of a key are dropped") {
    const std::vector<std::string> lines = withoutDescribingKeys(
        {"VIEW= -vtv", "\tVIEW= -vta", "view= -vth", "# VIEW= -vtl", "EXPOSURE=2"}, {"VIEW"});
    CHECK((lines == std::vector<std::string>{"\tVIEW= -vta", "# VIEW= -vtl", "EXPOSURE=2"}));
}

TEST_CASE("header: copying a header carries the lines as read") {
    const HdrImage source = pictureWithHeader(kMergedHeader);
    HdrImage copy;
    copyRadianceHeader(copy, source);
    CHECK(radianceCopiedHeaderLines(copy) == radianceCopiedHeaderLines(source));
    CHECK_NEAR(hdrExposureProduct(copy), 0.5, 1e-12);
}

TEST_CASE("header: colour keys on the top lines win over copied headers") {
    const std::vector<std::string> lines = {
        "#?RADIANCE",
        "\tLuminanceRGB= 0.21263901 0.71516868 0.07219232",
        "\tXYZCAM= 1 0 0 0 1 0 0 0 1",
        "LuminanceRGB= 0.26507413 0.67011463 0.06481124",
        "TargetPrimaries= 0.6400 0.3300 0.2900 0.6000 0.1500 0.0600",
        "FORMAT=32-bit_rle_rgbe",
    };
    const auto values = radianceDescribingValues(lines);
    CHECK(valueOf(values, "LuminanceRGB") == "0.26507413 0.67011463 0.06481124");
    CHECK(valueOf(values, "XYZCAM") == "<none>");
}

TEST_CASE("header: without colour keys on top, the nearest copied header gives them (pcomb)") {
    const std::vector<std::string> lines = {
        "#?RADIANCE",
        "pcomb -s 0.5 in.hdr",
        "\tLuminanceRGB= 0 1 0",
        "\tPRIMARIES= 1 0 0 1 0 0 0.3333 0.3333",
        "\tVIEW= -vta -vh 180 -vv 180",
        "\tEXPOSURE=2",
        "FORMAT=32-bit_rle_rgbe",
    };
    const auto values = radianceDescribingValues(lines);
    CHECK(valueOf(values, "LuminanceRGB") == "0 1 0");
    CHECK(valueOf(values, "PRIMARIES") == "1 0 0 1 0 0 0.3333 0.3333");
    CHECK(valueOf(values, "VIEW") == "<none>");
    CHECK_NEAR(radianceHeaderExposureProduct(lines), 1.0, 1e-12);
}

TEST_CASE("header: the nearest copy gives its colour keys as a whole") {
    const std::vector<std::string> lines = {
        "#?RADIANCE",
        "\t\tLuminanceRGB= 0.21263901 0.71516868 0.07219232",
        "\t\tPRIMARIES= 0.64 0.33 0.30 0.60 0.15 0.06 0.3127 0.3290",
        "\tLuminanceRGB= 0 1 0",
        "FORMAT=32-bit_rle_rgbe",
    };
    const auto values = radianceDescribingValues(lines);
    CHECK(valueOf(values, "LuminanceRGB") == "0 1 0");
    CHECK(valueOf(values, "PRIMARIES") == "<none>");
}

TEST_CASE("header: EXPOSURE multiplies over the top lines only") {
    const std::vector<std::string> lines = {"#?RADIANCE", "EXPOSURE=2", "\tEXPOSURE=4", "EXPOSURE= 0.25"};
    CHECK_NEAR(radianceHeaderExposureProduct(lines), 0.5, 1e-12);
    CHECK_NEAR(radianceHeaderExposureProduct({"#?RADIANCE", "FORMAT=32-bit_rle_rgbe"}), 1.0, 1e-12);
}

TEST_CASE("header: a later top line wins, and the cd/m2 mark is found") {
    const std::vector<std::string> lines = {
        "#?RADIANCE",
        "VIEW= -vta -vh 180 -vv 180",
        "VIEW= -vtv -vh 60 -vv 45",
        "HDRSPACE_COLOR= XYZ cd/m2",
    };
    const auto values = radianceDescribingValues(lines);
    CHECK(valueOf(values, "VIEW") == "-vtv -vh 60 -vv 45");
    CHECK(radianceValuesInCdm2(values));
    CHECK(!radianceValuesInCdm2(radianceDescribingValues({"#?RADIANCE", "HDRSPACE_COLOR= xyz"})));
}

TEST_CASE("header: colour keys are read as numbers of the right count") {
    const RadianceValues values = {
        {"TargetPrimaries", "0.64 0.33 0.30 0.60 0.15 0.06"},
        {"TargetWhitePoint", "0.3127 0.3290"},
        {"PRIMARIES", "0.640 0.330 0.290 0.600 0.150 0.060 0.333 0.333"},
        {"LuminanceRGB", "0.2126 0.7152 0.0722"},
        {"XYZCAM", "1 2 3"},
    };
    colour::Chromaticities c{};
    CHECK(radianceTargetPrimaries(values, c) && c == (colour::Chromaticities{0.64, 0.33, 0.30, 0.60, 0.15, 0.06, 0.3127, 0.3290}));
    CHECK(radiancePrimaries(values, c) && c[2] == 0.290 && c[7] == 0.333);
    std::array<double, 3> weights{};
    CHECK(radianceHeaderTriplet(values, "LuminanceRGB", weights) && weights[1] == 0.7152);
    colour::Matrix3 m{};
    CHECK(!radianceHeaderMatrix(values, "XYZCAM", m));
    CHECK(!radianceTargetPrimaries({{"TargetPrimaries", "0.64 0.33 0.30 0.60 0.15 0.06"}}, c));
    CHECK(!radianceHeaderTriplet({{"LuminanceRGB", "0.2 0.7"}}, "LuminanceRGB", weights));
}

TEST_CASE("header: sensor to XYZ is SENSOR2XYZ, or XYZCAM scaled by its premultipliers and inverted") {
    colour::Matrix3 m{};
    CHECK(radianceSensorToXyz({{"XYZCAM", "2 0 0 0 4 0 0 0 5"}, {"CAM_PREMULTIPLIERS", "0.5 0.25 0.2"}}, m));
    for (size_t row = 0; row < 3; ++row)
        for (size_t col = 0; col < 3; ++col)
            CHECK_NEAR(m[row][col], row == col ? 1.0 : 0.0, 1e-15);
    CHECK(!radianceSensorToXyz({{"XYZCAM", "2 0 0 0 4 0 0 0 5"}, {"CAM_PREMULTIPLIERS", "0.5 0.25 0.2 0.25"}}, m));
    CHECK(!radianceSensorToXyz({{"XYZCAM", "2 0 0 0 4 0 0 0 5"}, {"CAM_PREMULTIPLIERS", "0.5 0.25"}}, m));
    CHECK(radianceSensorToXyz({{"XYZCAM", "2 0 0 0 4 0 0 0 5"}}, m) && m[1][1] == 0.25);
    CHECK(radianceSensorToXyz({{"SENSOR2XYZ", "1 2 3 4 5 6 7 8 9"}, {"XYZCAM", "2 0 0 0 4 0 0 0 5"}}, m) && m[2][0] == 7.0);
    CHECK(!radianceSensorToXyz({{"XYZCAM", "1 2 3 2 4 6 0 0 1"}}, m));
}

TEST_CASE("header: plain Radiance, luminance camera and monochrome pictures are told apart") {
    const auto picture = [](std::vector<std::string> raw, std::vector<float> rgb) {
        HdrImage image = pictureWithHeader(raw);
        image.rgb = std::move(rgb);
        return image;
    };
    const std::vector<float> colour = {1.0f, 0.5f, 0.25f};
    CHECK(radianceLooksLikePlainRgb(picture({"#?RADIANCE", "FORMAT=32-bit_rle_rgbe"}, colour)));
    CHECK(radianceLooksLikePlainRgb(picture({"#?RADIANCE", "EXPOSURE=2"}, colour)));
    CHECK(!radianceLooksLikePlainRgb(picture({"#?RADIANCE", "FORMAT=32-bit_rle_xyze"}, colour)));
    CHECK(!radianceLooksLikePlainRgb(picture({"#?RADIANCE", "LuminanceRGB= 0 1 0", "FORMAT=32-bit_rle_rgbe"}, colour)));
    const HdrImage lmk = picture({"#?RADIANCE", "CAMERA= TechnoTeam LMK 5", "FORMAT=32-bit_rle_rgbe"}, colour);
    CHECK(radianceLooksLikeTechnoteamOrLmk(lmk) && !radianceLooksLikePlainRgb(lmk));
    CHECK(radiancePictureIsMonochrome(picture({"#?RADIANCE"}, {2.0f, 2.0f, 2.0f, 0.5f, 0.5f, 0.5f})));
    CHECK(!radiancePictureIsMonochrome(picture({"#?RADIANCE"}, colour)));
    CHECK(!radiancePictureIsMonochrome(picture({"#?RADIANCE"}, {})));
}
