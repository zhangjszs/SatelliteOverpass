"""Cross-check the built CLI against python-sgp4 and PROJ, without fetching live TLEs."""
import argparse
from datetime import datetime
import math
from pathlib import Path
import re
import subprocess
import tempfile

from pyproj import Transformer
from sgp4.api import Satrec
from sgp4.io import fix_checksum, verify_checksum
from sgp4.propagation import gstime


# Latitude, longitude, height in metres, interval in seconds, visibility threshold.
SITES = (
    (32.656465, 110.745166, 0, 60, 0),
    (-33.87, -70.64, 520, 67, 12),
    (0, 0, 0, 90, 0),
    (0, -180, 1000, 95, 3.2),
    (89.99, 115, 0, 31, 0),
    (-90, -120, 50, 65, 1),
    (64.84, -147.7, 188, 125, 7.5),
    (-77.84, 166.67, 25, 167, 8),
)
# Four decimal degrees in the export, milliseconds in UTC, 1e-9 days in stSatelliteIOE.
ANGLE_TOLERANCE_DEG = 0.0001
TIME_TOLERANCE_SEC = 0.001


def catalogue():
    demo = Path(__file__).resolve().parents[2] / "data" / "25262_TLE.txt"
    _, first, second = demo.read_text(encoding="ascii").splitlines()
    verify_checksum(first, second)
    yield "demo", first, second
    # Synthetic elements and IDs exercise leap day, year rollover and deep-space branches.
    # They do not describe satellites with the same IDs in a real catalogue.
    for index, (name, epoch, fields) in enumerate((
        ("polar", "24060.99999313", " 98.2100 165.8573 0013372 238.5321 220.0123 14.72844267"),
        ("retrograde", "24366.99199792", "113.1253  17.2624 0036109   0.3926 197.7268 14.11111111"),
        ("low-inclination", "25001.00000103", "  7.6674 334.1238 0002000   0.1254  21.0247 13.67353801"),
        ("sidereal", "24140.50000000", "  2.3100  55.0000 0001030  36.5000 220.3300  1.00271000"),
        ("elliptical", "24140.50000000", " 63.4300  15.0000 7000000 270.0000  10.0000  2.00600000"),
    ), 25545):
        a = fix_checksum(f"1 {index}{first[7:18]}{epoch}{first[32:]}")
        b = fix_checksum(f"2 {index} {fields}40000")
        yield name, a, b


def reference(sat, site):
    lat, lon, height, step, mask = site
    # Match the project's reference ellipsoid, not PROJ's default.
    topocentric = Transformer.from_pipeline(
        f"+proj=topocentric +lon_0={lon} +lat_0={lat} +h_0={height} +a=6378136.49 +rf=298.25642"
    )
    for offset in range(0, 86400, step):
        fraction = sat.jdsatepochF + offset / 86400
        error, (x, y, z), _ = sat.sgp4(sat.jdsatepoch, fraction)
        if error:
            raise ValueError(f"SGP4 error {error} at {offset}s")
        # Rotate TEME (km) to Earth-fixed axes (m), taking UT1 = UTC for this comparison.
        angle = gstime(sat.jdsatepoch + fraction)
        c, s = math.cos(angle), math.sin(angle)
        east, north, up = topocentric.transform(
            1000 * (x*c + y*s), 1000 * (y*c - x*s), 1000 * z, errcheck=True
        )
        elevation = math.degrees(math.atan2(up, math.hypot(east, north)))
        if elevation > mask:
            utc = (sat.jdsatepoch - 2440587.5 + fraction) * 86400
            yield offset, utc, elevation, math.degrees(math.atan2(east, north)) % 360


def compare(program, path, sat, site):
    lat, lon, height, step, mask = site
    out = path.with_suffix(".txt")
    out.unlink(missing_ok=True)
    run = subprocess.run([
        program, "--tle", path, "--output", out, "--norad", str(sat.satnum),
        "--latitude", str(lat), "--longitude", str(lon), "--height-m", str(height),
        "--step-seconds", str(step), "--min-elevation", str(mask),
    ], check=True, stdout=subprocess.PIPE, text=True, encoding="utf-8", timeout=30)
    expected = list(reference(sat, site))
    header, *rows = out.read_text(encoding="ascii").splitlines()
    if header != "JulianDate UTC Elevation_deg Azimuth_deg" or len(rows) != len(expected):
        raise AssertionError(f"Unexpected header or {len(rows)} samples, expected {len(expected)}")

    max_error = 0.
    windows = []
    for row, (offset, utc, elevation, azimuth) in zip(rows, expected, strict=True):
        jd, time, el, az = row.split()
        stamp = datetime.fromisoformat(time.replace("Z", "+00:00")).timestamp()
        check = (float(jd) - 2440587.5) * 86400
        if not (time.endswith("Z") and abs(stamp - utc) <= TIME_TOLERANCE_SEC
                and abs(check - utc) <= TIME_TOLERANCE_SEC):
            raise AssertionError(f"Time mismatch at {offset}s: {row}")
        errors = abs(float(el) - elevation), abs(math.remainder(float(az) - azimuth, 360))
        if not all(value <= ANGLE_TOLERANCE_DEG for value in errors):
            raise AssertionError(f"Angle mismatch at {offset}s: {row}, errors {errors}")
        max_error = max(max_error, *errors)
        if not windows or offset != windows[-1][0] + step:
            windows.append([offset, time, time])
        else:
            windows[-1][0], windows[-1][2] = offset, time

    reported = re.findall(r"#(\d+)  (\S+Z)  (\S+Z)", run.stdout)
    if reported != [(str(i), start, end) for i, (_, start, end) in enumerate(windows, 1)]:
        raise AssertionError(f"Visible windows differ: {reported}, expected {windows}")
    return len(rows), max_error


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    program = parser.parse_args().program.resolve(strict=True)
    cases = total = 0
    worst = 0.
    with tempfile.TemporaryDirectory() as root:
        path = Path(root) / "orbits.tle"
        records = list(catalogue())
        path.write_text("".join(f"{n}\n{a}\n{b}\n" for n, a, b in records), encoding="ascii")
        for name, a, b in records:
            sat = Satrec.twoline2rv(a, b)
            visible = 0
            for site in SITES:
                try:
                    count, error = compare(program, path, sat, site)
                except Exception as exc:
                    raise RuntimeError(f"Failed comparison for {name} at {site}") from exc
                cases += 1
                visible += count
                worst = max(worst, error)
            print(f"{name}: {visible} visible samples")
            total += visible
    print(f"Passed {cases} cases, {total} visible samples, maximum angular difference {worst:.7f} deg")


if __name__ == "__main__":
    main()
