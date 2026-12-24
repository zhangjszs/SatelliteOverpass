/**
 * @file SatelliteOverpassModern.cpp
 * @brief 现代化卫星过顶预报系统
 *
 * 使用现代C++特性重构的卫星过顶预报系统，
 * 提供卫星位置计算、坐标转换和过顶预报功能。
 *
 * 主要功能：
 * - TLE数据解析和轨道计算
 * - SGP4/SDP4轨道传播模型
 * - 多坐标系支持 (ECEF, BLH, NEU)
 * - 卫星过顶预报和观测数据输出
 * - 终端可视化输出（天空图、时间线、彩色报表）
 *
 * @author Original: Jizhang Sang (2002)
 * @author Modernized: kerwin_zhang
 * @version 2.1.0
 * @date 2026-02-08
 */

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "SatelliteOverpass.h"

namespace fs = std::filesystem;
using namespace SatelliteOverpass::Constants;
using namespace SatelliteOverpass::CoordinateSystem;
using namespace SatelliteOverpass::Visualization;

namespace {

// 所有命令行角度均用十进制度。仅在传给坐标转换器时转成弧度。
struct PredictionConfig
{
    std::string tleFilePath = "data/25262_TLE.txt";
    std::string outputFilePath = "output/25262_Result.txt";
    double latitude = 32.656465;
    double longitude = 110.745166;
    double height = 0;
    double minElevation = 0;
    int hours = 24;
    int stepSeconds = 60;
    int norad = 0;  // 默认选择文件中的首颗卫星
};

constexpr std::string_view usage = R"(Usage: SatelliteOverpassModern [options]
  --tle PATH            TLE file (default data/25262_TLE.txt)
  --output PATH         Results file (default output/25262_Result.txt)
  --norad ID            Numeric satellite ID (default first record)
  --latitude DEG        North positive, -90..90 (default 32.656465)
  --longitude DEG       East positive, -180..180 (default 110.745166)
  --height-m METRES     Site height, 0..10000000 (default 0)
  --min-elevation DEG   Strict lower bound, 0..90 (default 0)
  --hours N             Whole hours from TLE epoch, 1..168 (default 24)
  --step-seconds N      Whole seconds between samples, 1..86400 (default 60)
  --help                Show this help
)";

template<class T>
T number(std::string_view key, std::string_view value, T low, T high)
{
    T result{};
    const auto end = value.data() + value.size();
    const auto [ptr, error] = std::from_chars(value.data(), end, result);
    if (error != std::errc{} || ptr != end || !std::isfinite(result) || result < low || result > high) {
        throw std::invalid_argument(std::format("Invalid value for {}: {}", key, value));
    }
    return result;
}

PredictionConfig parseOptions(int argc, char* argv[])
{
    PredictionConfig c;
    for (int i = 1; i < argc; i += 2) {
        const std::string_view key = argv[i];
        if (i + 1 == argc || !*argv[i + 1] || std::string_view(argv[i + 1]).starts_with("--")) {
            throw std::invalid_argument(std::format("Missing value for {}", key));
        }
        const std::string_view value = argv[i + 1];
        if (key == "--tle") c.tleFilePath = value;
        else if (key == "--output") c.outputFilePath = value;
        else if (key == "--norad") c.norad = number(key, value, 1, 99999);
        else if (key == "--latitude") c.latitude = number(key, value, -90., 90.);
        else if (key == "--longitude") c.longitude = number(key, value, -180., 180.);
        else if (key == "--height-m") c.height = number(key, value, 0., 1e7);
        else if (key == "--min-elevation") c.minElevation = number(key, value, 0., 90.);
        else if (key == "--hours") c.hours = number(key, value, 1, 168);
        else if (key == "--step-seconds") c.stepSeconds = number(key, value, 1, 86400);
        else throw std::invalid_argument(std::format("Unknown option: {}", key));
    }
    return c;
}

std::string utc(double jd)
{
    using namespace std::chrono;
    const auto sinceEpoch = duration<double>((jd - 2440587.5) * 86400.);
    return std::format("{:%FT%T}Z", sys_time<milliseconds>{round<milliseconds>(sinceEpoch)});
}

struct Prediction
{
    double epoch;
    int satelliteID;
    std::vector<SkyPoint> samples;
    std::vector<SkyPoint> visible;
};

Prediction runPrediction(const PredictionConfig& config)
{
    cTLE2PosVel processor;
    std::vector<stSatelliteIOE> records;
    if (!processor.ReadAllTLE(records, config.tleFilePath.c_str()) || records.empty()) {
        throw std::runtime_error("Cannot read valid TLE data from " + config.tleFilePath);
    }
    const auto record = std::find_if(records.begin(), records.end(), [&](const auto& item) {
        return config.norad == 0 || item.nSatelliteID == config.norad;
    });
    if (record == records.end()) {
        throw std::runtime_error(std::format("NORAD ID {} not found", config.norad));
    }
    if (!processor.SetOrbitalElements(*record)) {
        throw std::runtime_error("Cannot initialise orbital elements");
    }
    processor.SetComputePositionOnly(false);

    const GeodeticPosition site(config.latitude * DEG2RAD, config.longitude * DEG2RAD, config.height);
    const CoordinateConverter converter;
    const auto origin = converter.toCartesian(site);
    Prediction prediction{record->GetRefJD(), record->nSatelliteID, {}, {}};

    // 按整数秒偏移采样 [历元, 终点)，不对儒略日连续做浮点累加。
    for (int offset = 0; offset < config.hours * 3600; offset += config.stepSeconds) {
        const double jd = prediction.epoch + offset / 86400.;
        std::array<double, 3> pos{}, vel{};
        if (!processor.ComputeECEFPosVel(jd, pos.data(), vel.data())) {
            throw std::runtime_error("Orbit propagation failed at " + utc(jd));
        }
        const auto view = converter.toSpherical(
            {pos[0] - origin.x, pos[1] - origin.y, pos[2] - origin.z}, site);
        if (!std::isfinite(view.distance) || view.distance <= 0 ||
            !std::isfinite(view.azimuth) || !std::isfinite(view.elevation)) {
            throw std::runtime_error("Invalid observation at " + utc(jd));
        }
        const SkyPoint point{view.azimuth * RAD2DEG, view.elevation * RAD2DEG, offset / 3600.};
        prediction.samples.push_back(point);
        if (point.elevation > config.minElevation) prediction.visible.push_back(point);
    }
    return prediction;
}

void saveResults(const PredictionConfig& config, const Prediction& prediction)
{
    const fs::path path(config.outputFilePath);
    if (fs::exists(path) && fs::equivalent(config.tleFilePath, path)) {
        throw std::invalid_argument("TLE input and output must be different files");
    }
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    std::ofstream out(path);
    if (!out) throw std::runtime_error("Cannot open output file: " + config.outputFilePath);

    out << "JulianDate UTC Elevation_deg Azimuth_deg\n";
    for (const auto& point : prediction.visible) {
        const double jd = prediction.epoch + point.timeHours / 24.;
        out << std::format("{:.10f} {} {:.4f} {:.4f}\n", jd, utc(jd), point.elevation, point.azimuth);
    }
    out.close();
    if (!out) throw std::runtime_error("Cannot write output file: " + config.outputFilePath);
}

void showResults(const PredictionConfig& config, const Prediction& prediction)
{
    TerminalVisualizer viz;
    viz.printBanner();
    viz.printInfo("TLE File", config.tleFilePath);
    viz.printInfo("NORAD ID", std::to_string(prediction.satelliteID));
    viz.printInfo("Site (lat, lon, m)", std::format("{}, {}, {}", config.latitude, config.longitude, config.height));
    viz.printInfo("Start UTC", utc(prediction.epoch));
    viz.printInfo("End UTC (exclusive)", utc(prediction.epoch + config.hours / 24.));
    viz.printInfo("Time Step", std::format("{} sec", config.stepSeconds));
    viz.printInfo("Elevation Mask", std::format("{} deg", config.minElevation));
    std::cout << std::format("  {} points computed, {} visible points.\n",
                             prediction.samples.size(), prediction.visible.size());

    const auto passes = TerminalVisualizer::extractPasses(prediction.samples, config.minElevation);
    std::cout << std::format("  Visible passes: {}\n", passes.size());
    if (passes.empty()) {
        viz.printWarning("No visible passes found in the prediction window.");
    } else {
        viz.drawSkyPlot(prediction.visible);
        viz.drawElevationTimeline(prediction.samples, 70, 18, config.minElevation);
        viz.printPassSummary(passes);
        viz.printHeader("First and last visible samples (UTC)");
        for (size_t i = 0; i < passes.size(); ++i) {
            std::cout << std::format("  #{}  {}  {}\n", i + 1,
                utc(prediction.epoch + passes[i].startTimeHours / 24.),
                utc(prediction.epoch + passes[i].endTimeHours / 24.));
        }
        const auto peak = std::max_element(passes.begin(), passes.end(), [](const auto& a, const auto& b) {
            return a.maxElevation < b.maxElevation;
        });
        std::cout << std::format("  Max pass elevation: {:.4f} deg\n", peak->maxElevation);
    }
    viz.printSuccess("Saved visible observations to " + config.outputFilePath);
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << usage;
        return 0;
    }
    try {
        const auto config = parseOptions(argc, argv);
        const auto prediction = runPrediction(config);
        saveResults(config, prediction);
        showResults(config, prediction);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
}
