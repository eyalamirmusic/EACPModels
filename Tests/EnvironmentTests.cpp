#include <EACPModels/Lighting/Directions.h>
#include <EACPModels/Lighting/HdrImage.h>
#include <EACPModels/Lighting/NeutralEnvironment.h>
#include <EACPModels/Lighting/SpecularBrdf.h>
#include <EACPModels/Lighting/SphericalHarmonics.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string_view>

using namespace nano;
using namespace EACPModels;

namespace
{
bool near(float a, float b, float tolerance)
{
    return std::abs(a - b) <= tolerance;
}

bool near(const Vec3& a, const Vec3& b, float tolerance)
{
    return near(a.x, b.x, tolerance) && near(a.y, b.y, tolerance)
           && near(a.z, b.z, tolerance);
}

Vector<std::uint8_t> bytesOf(std::string_view text)
{
    auto bytes = Vector<std::uint8_t> {};
    bytes.assign(text.begin(), text.end());
    return bytes;
}

HdrImage equirectOf(int height, Vec3 (*radiance)(const Vec3&))
{
    auto image = HdrImage::filled(height * 2, height, {});

    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto uv = Vec2 {(x + 0.5f) / image.width, (y + 0.5f) / image.height};
            image.set(x, y, radiance(equirectDirection(uv)));
        }

    return image;
}

const Vec3 sampleNormals[] = {{1.f, 0.f, 0.f},
                              {0.f, 1.f, 0.f},
                              {0.f, 0.f, -1.f},
                              {0.577f, -0.577f, 0.577f},
                              {-0.3f, 0.9f, 0.3f}};
} // namespace

auto tRgbeHandValues = test("Hdr/rgbeDecodeHandValues") = []
{
    check(near(decodeRgbe(128, 64, 32, 129), {1.f, 0.5f, 0.25f}, 0.f));
    check(near(decodeRgbe(128, 128, 128, 128), {0.5f, 0.5f, 0.5f}, 0.f));
    check(near(decodeRgbe(200, 0, 100, 136), {200.f, 0.f, 100.f}, 0.f));
    check(near(decodeRgbe(255, 255, 255, 0), {}, 0.f));

    auto encoded = encodeRgbe({1.f, 0.5f, 0.25f});
    check(encoded == Array<std::uint8_t, 4> {128, 64, 32, 129});
    check(encodeRgbe({}) == Array<std::uint8_t, 4> {0, 0, 0, 0});
};

auto tFlatFile = test("Hdr/decodeFlatFile") = []
{
    auto bytes = bytesOf("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 3\n");
    const std::uint8_t pixels[] = {128, 64,  32,  129, 0, 0,   0, 0,
                                   128, 128, 128, 130, 0, 128, 0, 129,
                                   200, 0,   100, 136, 1, 1,   1, 136};
    for (auto byte: pixels)
        bytes.add(byte);

    auto image = decodeHdr(bytes);
    check(image.has_value());
    if (!image)
        return;

    check(image->width == 3 && image->height == 2);
    check(near(image->at(0, 0), {1.f, 0.5f, 0.25f}, 1e-6f));
    check(near(image->at(1, 0), {}, 0.f));
    check(near(image->at(2, 0), {2.f, 2.f, 2.f}, 1e-6f));
    check(near(image->at(0, 1), {0.f, 1.f, 0.f}, 1e-6f));
    check(near(image->at(1, 1), {200.f, 0.f, 100.f}, 1e-4f));
    check(near(image->at(2, 1), {1.f, 1.f, 1.f}, 1e-6f));
};

auto tRunLengthFile = test("Hdr/decodeRunLengthScanline") = []
{
    auto bytes = bytesOf("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 8\n");

    // A new-style scanline: 2, 2, width, then each channel as one run of 8.
    const std::uint8_t scanline[] = {
        2, 2, 0, 8, 128 + 8, 128, 128 + 8, 64, 128 + 8, 32, 128 + 8, 129};
    for (auto byte: scanline)
        bytes.add(byte);

    auto image = decodeHdr(bytes);
    check(image.has_value());
    if (!image)
        return;

    check(image->width == 8 && image->height == 1);
    for (int x = 0; x < 8; ++x)
        check(near(image->at(x, 0), {1.f, 0.5f, 0.25f}, 1e-6f));
};

auto tEncodeRoundTrip = test("Hdr/encodeDecodeRoundTrip") = []
{
    auto image = HdrImage::filled(9, 4, {});
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
            image.set(x, y, {0.01f * (x + 1), 3.f * y + 0.5f, 100.f / (x + y + 1)});

    auto encoded = encodeHdr(image);
    auto decoded = decodeHdr(encoded);
    check(decoded.has_value());
    if (!decoded)
        return;

    check(decoded->width == 9 && decoded->height == 4);
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto expected = image.at(x, y);
            auto largest = std::max({expected.x, expected.y, expected.z});
            check(near(decoded->at(x, y), expected, largest / 64.f));
        }
};

auto tRejectsGarbage = test("Hdr/rejectsGarbageAndOtherFormats") = []
{
    check(!decodeHdr({}));
    auto otherFormat = bytesOf("#?RADIANCE\nFORMAT=24-bit_rgb\n\n-Y 1 +X 1\n");
    auto notAnImage = bytesOf("not an image at all");
    check(!decodeHdr(otherFormat));
    check(!decodeHdr(notAnImage));
    check(!loadHdr(FilePath {"/definitely/not/here.hdr"}));
};

auto tEquirectConvention = test("Equirect/conventionAndRoundTrip") = []
{
    check(near(equirectDirection({0.5f, 0.5f}), {1.f, 0.f, 0.f}, 1e-5f));
    check(near(equirectDirection({0.75f, 0.5f}), {0.f, 0.f, 1.f}, 1e-5f));
    check(near(equirectDirection({0.25f, 0.5f}), {0.f, 0.f, -1.f}, 1e-5f));
    check(near(equirectDirection({0.3f, 0.f}), {0.f, 1.f, 0.f}, 1e-5f));
    check(near(equirectDirection({0.3f, 1.f}), {0.f, -1.f, 0.f}, 1e-5f));

    for (const auto& normal: sampleNormals)
    {
        auto direction = normalize(normal);
        check(near(equirectDirection(equirectUv(direction)), direction, 1e-4f));
    }
};

auto tCubeFaces = test("Equirect/cubeFaceDirections") = []
{
    const Vec3 axes[] = {{1.f, 0.f, 0.f},
                         {-1.f, 0.f, 0.f},
                         {0.f, 1.f, 0.f},
                         {0.f, -1.f, 0.f},
                         {0.f, 0.f, 1.f},
                         {0.f, 0.f, -1.f}};

    for (int face = 0; face < cubeFaceCount; ++face)
    {
        check(near(cubeFaceDirection(face, {0.5f, 0.5f}), axes[face], 0.f));

        auto basis = cubeFaceBasis(face);
        check(near(cross(basis.down, basis.right), basis.forward, 0.f));
    }

    // The top row of a side face looks up, the top of +Y looks toward -Z.
    check(cubeFaceDirection(0, {0.5f, 0.f}).y > 0.9f);
    check(cubeFaceDirection(4, {0.5f, 0.f}).y > 0.9f);
    check(cubeFaceDirection(2, {0.5f, 0.f}).z < -0.9f);
    check(cubeFaceDirection(0, {1.f, 0.5f}).z < -0.9f);
    check(cubeFaceDirection(4, {1.f, 0.5f}).x > 0.9f);
};

auto tShConstant = test("SphericalHarmonics/constantEnvironmentIsConstant") = []
{
    auto value = Vec3 {0.25f, 1.5f, 4.f};
    auto image = HdrImage::filled(128, 64, value);
    auto radiance = projectEquirect(image);
    auto irradiance = IrradianceSH::fromRadiance(radiance);

    // Midpoint quadrature over the rows leaks about 0.07% of the value into the
    // zonal band-2 terms at this resolution; the cosine lobe quarters that.
    auto leakage = 1e-3f * length(value);

    for (int i = 1; i < shCoefficientCount; ++i)
        check(length(radiance.coefficients[i]) < leakage);

    for (const auto& normal: sampleNormals)
    {
        check(near(irradiance.evaluate(normal), value, 2e-3f));
        check(near(radiance.evaluate(normal), value, leakage));
    }
};

auto tShConstantShortcut = test("SphericalHarmonics/constantMatchesProjection") = []
{
    auto value = Vec3 {0.25f, 1.5f, 4.f};
    auto direct = IrradianceSH::constant(value);
    auto projected = IrradianceSH::fromRadiance(
        projectEquirect(HdrImage::filled(128, 64, value)));

    for (const auto& normal: sampleNormals)
    {
        check(near(direct.evaluate(normal), value, 1e-6f));
        check(near(direct.evaluate(normal), projected.evaluate(normal), 2e-3f));
    }
};

auto tShLinear = test("SphericalHarmonics/linearEnvironmentIsCosineConvolved") = []
{
    auto image = equirectOf(64,
                            [](const Vec3& direction)
                            {
                                auto value = 1.f + direction.y;
                                return Vec3 {value, value, value};
                            });
    auto irradiance = IrradianceSH::fromRadiance(projectEquirect(image));

    for (const auto& normal: sampleNormals)
    {
        auto unit = normalize(normal);
        auto expected = 1.f + 2.f / 3.f * unit.y;
        check(
            near(irradiance.evaluate(unit), {expected, expected, expected}, 2e-3f));
    }
};

auto tShQuadratic = test("SphericalHarmonics/quadraticRadianceReconstructs") = []
{
    auto image = equirectOf(96,
                            [](const Vec3& direction)
                            {
                                auto value = 2.f + direction.x * direction.z;
                                return Vec3 {value, 0.f, 1.f};
                            });
    auto radiance = projectEquirect(image);

    for (const auto& normal: sampleNormals)
    {
        auto unit = normalize(normal);
        auto expected = Vec3 {2.f + unit.x * unit.z, 0.f, 1.f};
        check(near(radiance.evaluate(unit), expected, 2e-3f));
    }
};

auto tNeutral = test("SphericalHarmonics/neutralEnvironmentIsLitFromAbove") = []
{
    auto image = makeNeutralEnvironment(64);
    check(image.isValid() && image.width == 128 && image.height == 64);

    auto irradiance = IrradianceSH::fromRadiance(projectEquirect(image));
    auto above = irradiance.evaluate({0.f, 1.f, 0.f});
    auto below = irradiance.evaluate({0.f, -1.f, 0.f});

    check(above.x > below.x * 1.5f);
    check(below.x > 0.f);
    check(near(above.x, above.y, 1e-4f) && near(above.y, above.z, 1e-4f));
};

auto tNight = test("SphericalHarmonics/nightEnvironmentIsDimAndBlue") = []
{
    auto towardsMoon = Vec3 {0.8f, 0.5f, 0.1f};
    auto image = makeNightEnvironment(towardsMoon, 64);
    check(image.isValid() && image.width == 128 && image.height == 64);

    auto irradiance = IrradianceSH::fromRadiance(projectEquirect(image));
    auto above = irradiance.evaluate({0.f, 1.f, 0.f});
    auto below = irradiance.evaluate({0.f, -1.f, 0.f});
    auto moonward = irradiance.evaluate(normalize(towardsMoon));
    auto away = irradiance.evaluate(-normalize(towardsMoon));

    check(above.z > above.x && above.z < 0.1f);
    check(below.z < above.z);
    check(moonward.z > away.z);
};

auto tBlueHour = test("SphericalHarmonics/blueHourIsBlueWithAWarmSunset") = []
{
    auto image = makeBlueHourEnvironment({0.f, 3.f, -1.f}, 64);
    check(image.isValid() && image.width == 128 && image.height == 64);

    auto irradiance = IrradianceSH::fromRadiance(projectEquirect(image));
    auto above = irradiance.evaluate({0.f, 1.f, 0.f});
    auto below = irradiance.evaluate({0.f, -1.f, 0.f});
    auto sunward = irradiance.evaluate({0.f, 0.f, -1.f});
    auto away = irradiance.evaluate({0.f, 0.f, 1.f});

    check(above.z > above.y && above.y > above.x);
    check(below.z < above.z);
    check(sunward.x > away.x && sunward.x / sunward.z > away.x / away.z);
};

auto tOvercast =
    test("SphericalHarmonics/overcastEnvironmentIsBrightAboveDarkBelow") = []
{
    auto towardsSun = Vec3 {-0.45f, 0.82f, 0.35f};
    auto image = makeOvercastEnvironment(towardsSun, 64);
    check(image.isValid() && image.width == 128 && image.height == 64);

    auto irradiance = IrradianceSH::fromRadiance(projectEquirect(image));
    auto above = irradiance.evaluate({0.f, 1.f, 0.f});
    auto below = irradiance.evaluate({0.f, -1.f, 0.f});
    auto sunward = irradiance.evaluate(normalize(towardsSun));
    auto away = irradiance.evaluate(-normalize(towardsSun));

    check(above.x > 0.5f && above.x > below.x * 3.f);
    check(sunward.x > away.x);
};

auto tBrdfReference = test("SpecularBrdf/splitSumReference") = []
{
    // A mirror reflects everything, Fresnel-weighted by Schlick at n . v.
    for (auto nDotV: {1.f, 0.7f, 0.3f, 0.05f})
    {
        auto mirror = integrateSpecularBrdf(nDotV, 0.f, 16);
        check(near(mirror.x + mirror.y, 1.f, 1e-4f));
        check(near(mirror.y, std::pow(1.f - nDotV, 5.f), 1e-4f));
    }

    // Single-scattering GGX loses energy as the surface roughens.
    auto previous = 1.f;
    for (int i = 1; i <= 8; ++i)
    {
        auto value = integrateSpecularBrdf(0.5f, i / 8.f, 1024);
        auto total = value.x + value.y;
        check(value.x >= 0.f && value.y >= 0.f);
        check(total <= previous + 5e-3f);
        previous = total;
    }

    check(previous < 0.9f && previous > 0.4f);
};

auto tHammersley = test("SpecularBrdf/hammersleyAndGgx") = []
{
    check(near(hammersley(0, 4).x, 0.f, 0.f) && near(hammersley(0, 4).y, 0.f, 0.f));
    check(near(hammersley(1, 4).y, 0.5f, 0.f));
    check(near(hammersley(2, 4).y, 0.25f, 0.f));
    check(near(hammersley(3, 4).y, 0.75f, 0.f));

    auto smooth = importanceSampleGgx({0.3f, 0.7f}, 0.f);
    check(near(smooth, {0.f, 0.f, 1.f}, 1e-5f));

    auto rough = importanceSampleGgx({0.3f, 0.7f}, 1.f);
    check(near(length(rough), 1.f, 1e-5f));
    check(rough.z < 0.9f);
};
