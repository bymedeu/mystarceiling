#include "cli/location.hh"
#include "launch_test_support.hh"

#include <filesystem>
#include <gtest/gtest.h>
#include <stdexcept>
#include <stdlib.h>
#include <string>
#include <string_view>

namespace
{
    using msc::cli::resolve_location;
    using msc::cli::ResolvedLocation;
    using msc::cli::test::LaunchTest;

    class LocationTest : public LaunchTest
    {
    protected:
        [[nodiscard]] std::filesystem::path places() const
        {
            return root / "synthetic-places.tsv";
        }
    };

    void expect_location(const ResolvedLocation& location, double latitude,
                         double longitude, std::string_view timezone = {})
    {
        const auto& observer = location.observer;
        EXPECT_DOUBLE_EQ(observer.get_latitude().get_angle().to_degrees(),
                         latitude);
        EXPECT_DOUBLE_EQ(observer.get_longitude().get_angle().to_degrees(),
                         longitude);
        if (timezone.empty())
            EXPECT_FALSE(location.timezone.has_value());
        else
        {
            ASSERT_TRUE(location.timezone.has_value());
            EXPECT_EQ(*location.timezone, timezone);
        }
    }

    std::string location_error(std::string_view input,
                               const std::filesystem::path& path = {})
    {
        try
        {
            (void)resolve_location(input, path);
        }
        catch (const std::runtime_error& error)
        {
            return error.what();
        }
        ADD_FAILURE() << "Expected location error for " << input;
        return {};
    }
} // namespace

TEST_F(LocationTest, DecimalCoordinatesNeedNeitherCatalogueNorDataHome)
{
    unsetenv("XDG_DATA_HOME");
    unsetenv("HOME");
    expect_location(resolve_location(" -33.8688 , +151.2093 "), -33.8688,
                    151.2093);
    expect_location(resolve_location("+90, +180", places()), 90, -180);
    expect_location(resolve_location("-90, -180"), -90, -180);
}

TEST(LocationCoordinatesTest, ParsesHemisphereAndDmsCoordinates)
{
    expect_location(resolve_location("43.6045°N 1.4440°E"), 43.6045, 1.4440);
    expect_location(resolve_location("33.8688°s, 151.2093°e"), -33.8688,
                    151.2093);
    expect_location(resolve_location("43°36′16″N 1°26′38″E"),
                    43.0 + 36.0 / 60 + 16.0 / 3600,
                    1.0 + 26.0 / 60 + 38.0 / 3600);
    expect_location(resolve_location("43°36'16.5\"S 1°26'38\"W"),
                    -(43.0 + 36.0 / 60 + 16.5 / 3600),
                    -(1.0 + 26.0 / 60 + 38.0 / 3600));
    expect_location(resolve_location("90°0′0″N 180°0′0″E"), 90, -180);
}

TEST(LocationCoordinatesTest, ParsesSignedFixedWidthIsoCoordinates)
{
    expect_location(resolve_location("+43.6045+001.4440/"), 43.6045, 1.4440);
    expect_location(resolve_location("-07-180/"), -7, -180);
}

TEST_F(LocationTest, RejectsInvalidCoordinatesBeforeOpeningTheCatalogue)
{
    for (const std::string_view input : {"91, 1",
                                         "1, 180.001",
                                         "0, -180.001",
                                         "43, 1, 2",
                                         "43,",
                                         "99e999, 1",
                                         "nan, infinity",
                                         "1, ++2",
                                         "43°N 1°N",
                                         "43° 1°E",
                                         "43 N, 1 E",
                                         "-43°N 1°E",
                                         "43°N +1°W",
                                         "43°60′0″N 1°0′0″E",
                                         "43°0′60″N 1°0′0″E",
                                         "90°0′0.1″N 1°0′0″E",
                                         "43°N 180°0′1″W",
                                         "+43.6045+001.4440",
                                         "+43+01/",
                                         "+4+001/",
                                         "+43+001+12/"})
        EXPECT_TRUE(
            location_error(input, places()).starts_with("Invalid coordinates"))
            << input;
}

TEST_F(LocationTest, MatchesVersionOnePlacesWithoutTimezone)
{
    write(places(),
          "MSC_PLACES\t1\n"
          "# synthetic catalogue\n"
          "1\tCórdoba\tCordoba\tAR\tArgentina\tAR.05\tCórdoba\t"
          "Cordoba\t-31.42\t-64.18\n"
          "2\t6 October City\t\tEG\tEgypt\t\t\t\t29.938\t30.920\n");
    expect_location(resolve_location("Córdoba, Córdoba, Argentina", places()),
                    -31.42, -64.18);
    expect_location(resolve_location(" cordoba , CORDOBA , ar ", places()),
                    -31.42, -64.18);
    expect_location(resolve_location("6 October City, Egypt", places()), 29.938,
                    30.920);
    for (const std::string_view input :
         {"Cordob, AR", "CÓRDOBA, AR", "Cordoba, AR.05, AR", "Cordoba, Arg"})
        EXPECT_TRUE(
            location_error(input, places()).starts_with("No matching location"))
            << input;
}

TEST_F(LocationTest, ResolvesVersionTwoTimezonesWithoutConsultingTheTzdb)
{
    write(places(),
          "MSC_PLACES\t2\n"
          "# synthetic catalogue\n"
          "1\tCórdoba\tCordoba\tAR\tArgentina\tAR.05\tCórdoba\t"
          "Cordoba\t-31.42\t-64.18\tAmerica/Argentina/Cordoba\n"
          "2\tTown\t\tFR\tFrance\t\t\t\t40\t2\tEtc/GMT+5\n"
          "3\tOther\t\tFR\tFrance\t\t\t\t40\t3\tEurope/Synthetic-Zone\n"
          "4\tNo Zone\t\tFR\tFrance\t\t\t\t40\t4\t\n");
    expect_location(resolve_location("Cordoba, Cordoba, AR", places()), -31.42,
                    -64.18, "America/Argentina/Cordoba");
    expect_location(resolve_location("Town, FR", places()), 40, 2, "Etc/GMT+5");
    expect_location(resolve_location("Other, FR", places()), 40, 3,
                    "Europe/Synthetic-Zone");
    expect_location(resolve_location("No Zone, FR", places()), 40, 4);
    expect_location(resolve_location("40, 2", places()), 40, 2);
}

TEST_F(LocationTest, SortsAndDeduplicatesAmbiguityLabels)
{
    write(places(),
          "MSC_PLACES\t2\n"
          "2\tTown\tTown\tFR\tFrance\tFR.Z\tZulu\t\t40\t2\tEurope/Paris\n"
          "9\tTown\t\tFR\tFrance\tFR.A\tA \"Region\"\\Name\t\t40\t3\tUTC\n"
          "9\tTown\tTown\tFR\tFrance\tFR.A\tA \"Region\"\\Name\t\t40\t3\tUTC\n"
          "10\tTown\t\tFR\tFrance\tFR.A\tA \"Region\"\\Name\t\t40\t1\tUTC\n"
          "11\tTown\t\tFR\tFrance\t\t\t\t40\t4\t\n");
    EXPECT_EQ(location_error("Town, fr", places()),
              "Ambiguous location: \"Town, A \\\"Region\\\"\\\\Name, France "
              "(40, 3)\", \"Town, A \\\"Region\\\"\\\\Name, France (40, 1)\", "
              "\"Town, France\", \"Town, Zulu, France\"");
    expect_location(resolve_location("Town, Zulu, France", places()), 40, 2,
                    "Europe/Paris");
}

TEST_F(LocationTest, UsesDefaultCatalogueOnlyForValidCityQueries)
{
    write(root / "data/mystarceiling/locations/places.tsv",
          "MSC_PLACES\t1\n1\tTown\t\tFR\tFrance\t\t\t\t40\t180\n");
    expect_location(resolve_location("Town, FR"), 40, -180);
    for (const std::string_view input :
         {"", "Town", ", Country", "Town, Region,", "Town, , Country",
          "Town, Region, Country, Other"})
        EXPECT_TRUE(
            location_error(input, places()).starts_with("Invalid location"))
            << input;
}

TEST_F(LocationTest, ReportsMissingCatalogueAndNoMatchesSeparately)
{
    const auto missing = location_error("Town, FR", places());
    EXPECT_TRUE(missing.starts_with("Missing place catalogue"));
    EXPECT_TRUE(missing.contains(places().string()));
    write(places(), "MSC_PLACES\t1\n# empty synthetic catalogue\n");
    EXPECT_EQ(location_error("Town, FR", places()),
              "No matching location: \"Town, FR\"");
}

TEST_F(LocationTest, RejectsMalformedHeadersAndRecords)
{
    for (const std::string_view text :
         {"MSC_PLACES\t3\n", "MSC_PLACES\t1\t\n", "MSC_PLACES\t1\nID\tCity\n",
          "MSC_PLACES\t1\n1\tTown\t\tFR\tFrance\t\t\t\t40\t10\textra\n",
          "MSC_PLACES\t1\nx\tTown\t\tFR\tFrance\t\t\t\t40\t10\n",
          "MSC_PLACES\t1\n1\tT\xffwn\t\tFR\tFrance\t\t\t\t40\t10\n"})
    {
        write(places(), std::string{text});
        EXPECT_TRUE(location_error("Town, FR", places())
                        .starts_with("Malformed place catalogue"))
            << text;
    }
}

TEST_F(LocationTest, ValidatesVersionTwoRowsAfterAMatch)
{
    const std::string prefix =
        "MSC_PLACES\t2\n2\tTown\t\tFR\tFrance\t\t\t\t40\t10\tEurope/Paris\n";
    for (const std::string_view row :
         {"3\tOther\t\tFR\tFrance\t\t\t\t40\t2\n",
          "3\tOther\t\tFR\tFrance\t\t\t\t40\t2\tUTC\textra\n",
          "1\tOther\t\tFR\tFrance\t\t\t\t40\t2\tUTC\n",
          "3\tOther\t\tFR\tFrance\t\t\t\t40\t2\t../UTC\n",
          "3\tOther\t\tFR\tFrance\t\t\t\t40\t2\t UTC\n",
          "3\tOther\t\tFR\tFrance\t\t\t\t40\t2\tEurope/\n"})
    {
        write(places(), prefix + std::string{row});
        const auto error = location_error("Town, FR", places());
        EXPECT_TRUE(error.starts_with("Malformed place catalogue")) << row;
        EXPECT_TRUE(error.contains("line 3")) << error;
    }
}

TEST_F(LocationTest, ValidatesUnmatchedRecordsAfterAMatch)
{
    const std::string prefix =
        "MSC_PLACES\t1\n2\tTown\t\tFR\tFrance\t\t\t\t40\t10\n";
    for (const std::string_view row :
         {"3\tOther\t\tFR\tFrance\t\t\t\tNaN\t2\n",
          "3\tOther\t\tFR\tFrance\t\t\t\t40\t181\n",
          "3\tOther\t\tFR\tFrance\t\t\t\t91\t2\n",
          "3\tOther\t\tFR\tFrance\t\t\t\t40\t1e400\n",
          "1\tOther\t\tFR\tFrance\t\t\t\t40\t2\n", "# late provenance\n"})
    {
        write(places(), prefix + std::string{row});
        const auto error = location_error("Town, FR", places());
        EXPECT_TRUE(error.starts_with("Malformed place catalogue")) << row;
        EXPECT_TRUE(error.contains("line 3")) << error;
    }
}
