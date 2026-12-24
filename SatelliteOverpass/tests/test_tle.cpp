#include <gtest/gtest.h>
#include "SatelliteOverpass.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace {

const std::string line1 = "1 25544U 98067A   24140.50000000  .00016717  00000-0  10270-3 0  9991";
const std::string line2 = "2 25544  51.6400 200.0000 0007000  50.0000 310.0000 15.50000000400001";

// Recompute the check digit so each malformed field is tested independently.
std::string replaceField(std::string row, size_t start, std::string value)
{
    row.replace(start, value.size(), value);
    int sum = 0;
    for (char c : row.substr(0, 68)) {
        if (c == '-') ++sum;
        if (c >= '0' && c <= '9') sum += c - '0';
    }
    row[68] = static_cast<char>('0' + sum % 10);
    return row;
}

class TLETest : public testing::Test
{
protected:
    cTLE2PosVel processor;
    std::vector<stSatelliteIOE> records;
    std::string name = std::string(testing::UnitTest::GetInstance()->current_test_info()->name()) + ".tle";

    void write(const std::string& text)
    {
        std::ofstream file(name, std::ios::binary);
        file << text;
        file.close();
        ASSERT_TRUE(file);
    }

    void TearDown() override { std::filesystem::remove(name); }
};

TEST_F(TLETest, TitlesCommentsAndNumericSelection)
{
    write("# catalogue\r\n\r\nISS\r\n" + line1 + "\r\n" + line2 + "\r\n" +
          replaceField(line1, 2, "12345") + "\n" + replaceField(line2, 2, "12345") + "\n# end");
    ASSERT_TRUE(processor.ReadAllTLE(records, name.c_str()));
    ASSERT_EQ(records.size(), 2u);
    EXPECT_EQ(records[0].Line1, "ISS");
    EXPECT_EQ(records[0].Line3, line2);
    EXPECT_DOUBLE_EQ(records[0].GetRefJD(), 2460450.0);
    EXPECT_NEAR(records[0].pfElement7to18[2], 0.00010270, 1e-10);
    EXPECT_TRUE(records[1].Line1.empty());

    records.clear();
    int ids[] = {42, 12345};
    ASSERT_TRUE(processor.ReadAllTLE(records, name.c_str(), 2, ids));
    ASSERT_EQ(records.size(), 1u);
    EXPECT_EQ(records.front().nSatelliteID, 12345);
    EXPECT_FALSE(processor.ReadAllTLE(records, name.c_str(), 1, nullptr));
    EXPECT_TRUE(processor.ReadTLE(25544, name.data()));
    EXPECT_FALSE(processor.ReadTLE(123, name.data()));
}

TEST_F(TLETest, RejectsPartialCatalogWithoutChangingOutput)
{
    records.emplace_back();
    records[0].nSatelliteID = 42;
    const std::string valid = line1 + "\n" + line2 + "\n";
    for (auto tail : {line1, line2, line1 + "\n2 25544", line1 + "\n" + line1,
                      line1 + "\n" + replaceField(line2, 2, "25545"), std::string("title")}) {
        write(valid + tail);
        EXPECT_FALSE(processor.ReadAllTLE(records, name.c_str()));
        ASSERT_EQ(records.size(), 1u);
        EXPECT_EQ(records[0].nSatelliteID, 42);
    }
}

TEST_F(TLETest, RejectsInvalidFieldsAndBadChecksum)
{
    for (auto row : {line2.substr(0, 68) + "0", replaceField(line2, 8, " 51.6bad"),
                     replaceField(line2, 8, "181.0000"), replaceField(line2, 17, "     nan"),
                     replaceField(line2, 52, "00.00000000"), replaceField(line2, 52, "99.00000000")}) {
        write(line1 + "\n" + row);
        EXPECT_FALSE(processor.ReadAllTLE(records, name.c_str())) << row;
    }
    for (auto row : {line1.substr(0, 68) + "4", replaceField(line1, 20, "367"),
                     replaceField(line1, 18, "23366"), replaceField(line1, 53, " 10x70-3")}) {
        write(row + "\n" + line2);
        EXPECT_FALSE(processor.ReadAllTLE(records, name.c_str())) << row;
    }
    EXPECT_TRUE(records.empty());
}

TEST_F(TLETest, EpochYearRolloverAndLeapDay)
{
    write(replaceField(line1, 18, "57") + "\n" + line2 + "\n" +
          replaceField(line1, 18, "56") + "\n" + line2 + "\n" +
          replaceField(line1, 18, "24366") + "\n" + line2);
    ASSERT_TRUE(processor.ReadAllTLE(records, name.c_str()));
    ASSERT_EQ(records.size(), 3u);
    EXPECT_DOUBLE_EQ(records[0].GetRefJD(), 2435979.);
    EXPECT_DOUBLE_EQ(records[1].GetRefJD(), 2472138.);
    EXPECT_DOUBLE_EQ(records[2].GetRefJD(), 2460676.);
}

} // namespace
