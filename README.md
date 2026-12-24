# SatelliteOverpass 卫星过顶预报系统 v2.0.0

<p align="center">
  <b>现代化 C++20 卫星过顶预报系统</b><br>
  <i>Modern C++20 Satellite Pass Prediction System</i>
</p>

## 🎯 项目简介

SatelliteOverpass 是一个基于 **C++20** 的卫星过顶预报系统，用于计算和预测卫星在指定地面测站上空的过顶情况。该系统使用 TLE（Two-Line Element）轨道数据，通过 SGP4/SDP4 模型计算卫星位置，并输出卫星相对于测站的方位角、高度角等观测信息。

### ✨ 现代化特性 (v2.0.0)

- **C++20 标准**：使用 `std::numbers`、`constexpr`、`std::format` 等现代特性
- **模块化设计**：清晰的命名空间和类层次结构
- **异常安全**：完善的错误处理机制，使用 `Result<T>` 类型
- **单元测试**：基于 Google Test 的完整测试覆盖
- **CMake 支持**：跨平台构建系统
- **向后兼容**：保留传统 API 接口

**原作者**：Jizhang Sang  
**现代化重构**：kerwin_zhang  
**开发时间**：2002年 (原始) / 2026年 (现代化)  
**许可证**：MIT License

---

## 快速开始

在仓库根目录运行以下命令。默认输入为 `data/25262_TLE.txt`，程序会创建 `output/`，并将结果写入 `output/25262_Result.txt`。相对路径从运行命令的目录解析。

需要 CMake 3.20 或更高版本和支持 C++20 `std::format`、`std::chrono` 格式化的标准库。测试默认开启，CMake 首次配置会下载 GoogleTest 1.14.0。离线构建可指定本地源码目录 `-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/path/to/googletest`，仅构建程序可用 `-DBUILD_TESTING=OFF`。

### Linux（GCC 14）

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 3
ctest --test-dir build --output-on-failure
./build/bin/SatelliteOverpassModern
```

### Windows（Visual Studio 2022）

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\bin\Release\SatelliteOverpassModern.exe
```

传统入口 `SatelliteOverpassLegacy` 依赖 Windows API，仅在 Windows 构建。

## 预报示例

随仓库提供的是历史演示数据。虽然沿用了旧文件名，数据行中的 NORAD 编号为 **25544**，历元为 **2024-05-19 12:00 UTC**。默认测站在北纬 32.656465°、东经 110.745166°，椭球高 0 米。程序从历元开始，每 60 秒算一次，持续 24 小时，不含结束时刻。

默认样例应得到 1440 个采样点，仰角大于 0° 的有 58 个，共 7 段，最高采样仰角约为 39.3454°。第一段的首末可见采样时间是 15:11 和 15:20 UTC。输出时间取决于采样步长，过境起止和峰值没有插值。这里的可见性仅按几何仰角判断，未考虑光照、天气和地形。

例如，选择同一颗卫星，改用南纬 33.87°、西经 70.64° 的测站，仅导出仰角大于 12° 的记录。

```bash
./build/bin/SatelliteOverpassModern --tle data/25262_TLE.txt --norad 25544 \
  --latitude -33.87 --longitude -70.64 --height-m 520 \
  --hours 24 --step-seconds 67 --min-elevation 12 --output output/west.txt
```

| 参数 | 含义 | 默认值 |
|---|---|---|
| `--tle`、`--output` | 输入和输出文件，必须是不同文件 | 见快速开始 |
| `--norad` | 数字卫星编号，1 到 99999 | 文件第一条记录 |
| `--latitude`、`--longitude` | 十进制度，北纬、东经为正 | 32.656465、110.745166 |
| `--height-m` | 椭球高，0 到 10000000 米 | 0 |
| `--hours` | 从 TLE 历元开始的整小时数，1 到 168 | 24 |
| `--step-seconds` | 整数秒，1 到 86400 | 60 |
| `--min-elevation` | 仰角须严格大于该值，0° 到 90° | 0 |

用 `--help` 查看参数。程序先校验整个输入文件，再选择第一个匹配的记录。输入不合法、指定编号不存在、轨道计算出错或文件保存失败均返回非零退出码。若计算成功但没有满足条件的采样点，程序会覆盖旧结果，仅保留表头。

## 库和测试

CMake 目标 `SatelliteOverpassLib` 提供头文件搜索路径。下面的示例演示如何把测站经纬度换算为地心地固坐标（ECEF）。

```cpp
#include <SatelliteOverpass.h>
#include <iostream>

int main()
{
    using namespace SatelliteOverpass;
    CoordinateSystem::CoordinateConverter converter;
    const auto site = converter.toCartesian({
        32.656465 * Constants::DEG2RAD, 110.745166 * Constants::DEG2RAD, 0.0
    });
    std::cout << site.x << ' ' << site.y << ' ' << site.z << '\n';
}
```

坐标、TLE 和命令行回归测试位于 `SatelliteOverpass/tests/`。单独运行这些测试可用以下命令。

```bash
ctest --test-dir build -C Release -R 'CoordinateTest|TLETest|PredictionCLI' --output-on-failure
```

### 数值交叉验证

Linux CI 还用 Python 的 sgp4 和 PROJ 独立计算参考结果。该步骤对 C++ 程序的构建和运行没有额外依赖。在已激活的 Python 3.12 虚拟环境中，可从仓库根目录复现。

```bash
python -m pip install --only-binary=:all: sgp4==2.27 pyproj==3.8.0
python SatelliteOverpass/tests/compare_orbits.py build/bin/SatelliteOverpassModern
```

测试将样例和 5 套合成轨道分别放在 8 组测站与采样条件下运行，覆盖极点、西经、闰日、跨年及深空传播分支。逐行比较导出的儒略日和 UTC 时间（容差 1 毫秒）、仰角和方位角（容差 0.0001°），并检查终端显示的每段首末采样时刻。对照沿用项目的椭球参数，并取 UT1 约等于 UTC。这些容差只用于程序间比较，实际观测误差还受轨道数据和模型影响。

## 🏗️ 核心模块

### 1. Core 模块（核心）

| 文件 | 描述 | 特性 |
|------|------|------|
| `Constants.h` | 数学/物理常量 | `constexpr`, `std::numbers::pi` |
| `Exceptions.h` | 异常处理系统 | `Result<T>`, `std::source_location` |
| `DataStructures.h` | 数据结构 | 强类型，资源管理 |

### 2. Math 模块（数学）

| 文件 | 描述 | 特性 |
|------|------|------|
| `CoordinateSystem.h` | 坐标转换 | BLH↔ECEF↔NEU, 异常安全 |

### 3. Time 模块（时间）

| 文件 | 描述 | 特性 |
|------|------|------|
| `DateTime.h` | 儒略日计算 | UTC/JD/MJD 转换 |
| `GreenwichSiderealTime.h` | 恒星时 | 高精度 GST 计算 |

### 4. Orbit 模块（轨道）

| 文件 | 描述 | 特性 |
|------|------|------|
| `OrbitalElements.h` | TLE解析 | SGP4/SDP4 模型 |

---

## 📊 性能对比

| 指标 | 原始代码 | 现代化代码 | 改进 |
|------|---------|-----------|------|
| **编译时优化** | ❌ 无 | ✅ `constexpr` | 常量表达式求值 |
| **内存安全** | ⚠️ 裸指针 | ✅ RAII | 自动资源管理 |
| **错误处理** | ⚠️ 返回码 | ✅ 异常+Result | 更安全 |
| **类型安全** | ⚠️ 弱类型 | ✅ 强类型 | 编译时检查 |
| **代码可读性** | ⚠️ 匈牙利命名 | ✅ 现代命名 | 更易维护 |
| **单元测试** | ❌ 无 | ✅ Google Test | 质量保证 |

---

## 文件格式

### TLE 输入

每条记录由可选的标题和两行各 69 列的 TLE 组成。支持空行、以 `#` 开头的注释和 CRLF 换行。两行的数字卫星编号必须匹配，第 69 列为校验位。若旧拷贝校验失败，请核对源数据或使用仓库中的样例。预报新的时间段需要换用相应历元的 TLE。

```text
ISS (ZARYA)
1 25544U 98067A   24140.50000000  .00016717  00000-0  10270-3 0  9991
2 25544  51.6400 200.0000 0007000  50.0000 310.0000 15.50000000400001
```

### 现代程序输出

每个可见采样点占一行。四列用空格分隔，依次为儒略日、UTC 时间、仰角和方位角。角度单位为度，方位角从正北顺时针量起。

```text
JulianDate UTC Elevation_deg Azimuth_deg
2460450.1326388889 2024-05-19T15:11:00.000Z 3.3919 192.8944
```

## ⚠️ 注意事项

1. **TLE 数据时效性**：TLE 数据需要定期更新以保证预报精度，建议使用最新的轨道数据
2. **预报精度**：预报精度随时间推移而降低，通常建议在 TLE 历元后 1-2 周内使用
3. **计算资源**：程序使用双精度浮点数进行轨道计算，确保足够的计算精度
4. **向后兼容**：传统 API 仍然可用，但建议新代码使用现代化接口

---

## 🛠️ 开发指南

### 代码规范

- 使用 **PascalCase** 命名类和结构体
- 使用 **camelCase** 命名函数和变量
- 使用 **UPPER_SNAKE_CASE** 命名宏和常量
- 所有函数应使用 `[[nodiscard]]` 标记重要返回值
- 优先使用 `constexpr` 进行编译时计算
- 使用 `noexcept` 标记不抛出异常的函数

### 添加新模块

1. 在 `include/` 下创建新的子目录
2. 添加头文件，使用 `#pragma once` 保护
3. 使用 `namespace SatelliteOverpass::ModuleName`
4. 在 `SatelliteOverpass.h` 中添加包含
5. 在 `tests/` 中添加对应的单元测试

### 贡献代码

1. Fork 本仓库
2. 创建特性分支 (`git checkout -b feature/AmazingFeature`)
3. 提交更改 (`git commit -m 'Add some AmazingFeature'`)
4. 推送到分支 (`git push origin feature/AmazingFeature`)
5. 创建 Pull Request

---

## 📜 许可证

本项目采用 **MIT 许可证**，详情请参阅 [LICENSE](LICENSE) 文件。

```
MIT License

Copyright (c) 2026 SatelliteOverpass Project
Original Code Copyright (c) 2002 Electro Optic Systems Australia (EOS)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## 📮 联系方式

- **维护者**：kerwin_zhang
- **邮箱**：zhangjszs@foxmail.com
- **项目主页**：[GitHub 仓库链接]

如有问题或建议，欢迎：
- 提交 [Issue](../../issues)
- 发送 [Pull Request](../../pulls)
- 直接发送邮件

---

## 🔄 更新日志

### v2.0.0 (2026-02-11) - 现代化重构

#### ✨ 新特性
- 全面升级到 C++20 标准
- 新的模块化头文件结构 (`include/`)
- 引入 `SatelliteOverpass.h` 主头文件
- 添加 Google Test 单元测试框架
- 支持 CMake 跨平台构建
- 实现 `Result<T>` 类型用于错误处理
- 使用 `std::numbers` 标准数学常量
- 添加 `[[nodiscard]]` 属性优化代码安全

#### 🚀 性能优化
- 使用 `constexpr` 进行编译时计算
- 优化坐标转换算法精度
- 异常安全保证

#### 📚 文档改进
- 完整的 Doxygen 风格文档
- 详细的 README 说明
- 使用示例和 API 文档

#### 🧪 质量保证
- 新增 15+ 单元测试用例
- 常量定义测试
- 坐标转换精度测试（误差 < 1e-6）
- 异常处理测试

### v1.0.0 (2002) - 初始版本
- 基础卫星过顶预报功能
- TLE 数据解析和 SGP4/SDP4 模型
- 多种坐标系转换支持
- 原始代码由 Jizhang Sang 开发

---

<p align="center">
  <b>Made with ❤️ for Space Technology</b><br>
  <i>为空间技术而制</i>
</p>
