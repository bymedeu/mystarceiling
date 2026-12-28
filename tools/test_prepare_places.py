"""Exercise offline GeoNames preparation with synthetic source files."""

import hashlib
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile

from tools import prepare_places


SCRIPT = Path(__file__).with_name("prepare_places.py").resolve()


def city(
    geoname_id=2,
    *,
    name="Montréal",
    lat="45.5000000",
    lon="-73.57",
    cc="CA",
    admin="10",
    zone="America/Toronto",
):
    fields = [
        str(geoname_id),
        name,
        "Montreal",
        "Alternate name",
        lat,
        lon,
        "P",
        "PPL",
        cc,
        "XX",
        admin,
        "",
        "",
        "",
        "1000",
        "",
        "0",
        zone,
        "2025-01-01",
    ]
    return "\t".join(fields)


class PreparePlacesTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(TemporaryDirectory()))
        self.source = self.root / "sources"
        self.source.mkdir()
        self.output = self.root / "index" / "places.tsv"
        self.countries = self.source / "countryInfo.txt"
        self.countries.write_text(
            "#ISO\tISO3\tISO-Numeric\tfips\tCountry\r\n"
            + "CA\tCAN\t124\tDA\tCanada"
            + "\t" * 14
            + "\r\n"
            + "ES\tESP\t724\tSP\t"
            + "\t" * 12
            + "\r\n",
            encoding="utf-8",
        )
        (self.source / "admin1CodesASCII.txt").write_text(
            "CA.10\tQuébec\tQuebec\t6115047\nES.10\tExtremadura\tExtremadura\t2514169\n",
            encoding="utf-8",
        )

    def write_cities(self, *rows, member="cities1000.txt"):
        with ZipFile(self.source / "cities1000.zip", "w") as archive:
            archive.writestr(member, "\n".join(rows) + "\n")
            archive.writestr("../extra.txt", "not part of the place index")

    def run_importer(self, *options, env=None):
        return subprocess.run(
            [sys.executable, SCRIPT, "--source-dir", self.source, *options],
            cwd=self.root,
            capture_output=True,
            text=True,
            env=env,
            check=False,
        )

    def import_successfully(self, *options, env=None):
        result = self.run_importer(*options, env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result

    def test_joins_and_repeated_runs_are_byte_stable(self):
        self.write_cities(
            city(10, name="Unknown region", lon="+180.000", admin="00"),
            city(),
            city(11, name="No region", lat="+45.5000000", cc="XK", admin=""),
            city(12, name="No country name", cc="ES"),
            city(13, name="No country code", cc=""),
            city(),
        )
        result = self.import_successfully("--output", self.output)
        self.assertIn(
            "Skipped 1 GeoNames records without a country code", result.stderr
        )
        first = self.output.read_bytes()
        self.import_successfully("--output", self.output)
        self.assertEqual(self.output.read_bytes(), first)
        self.assertFalse((self.root / "extra.txt").exists())
        header, license_line, *lines = first.decode("utf-8").splitlines()
        self.assertEqual(header, "MSC_PLACES\t2")
        self.assertTrue(license_line.startswith("# "))
        self.assertIn("CC BY 4.0", license_line)
        for line, filename in zip(
            lines, ("cities1000.zip", "countryInfo.txt", "admin1CodesASCII.txt")
        ):
            digest = hashlib.sha256((self.source / filename).read_bytes()).hexdigest()
            self.assertEqual(
                line, f"# {prepare_places.SOURCE_URL}{filename} SHA256 {digest}"
            )
        self.assertEqual(
            lines[3:],
            [
                "2\tMontréal\tMontreal\tCA\tCanada\tCA.10\tQuébec\tQuebec\t45.5000000\t-73.57\tAmerica/Toronto",
                "10\tUnknown region\tMontreal\tCA\tCanada\tCA.00\t\t\t45.5000000\t-180\tAmerica/Toronto",
                "11\tNo region\tMontreal\tXK\tXK\t\t\t\t+45.5000000\t-73.57\tAmerica/Toronto",
                "12\tNo country name\tMontreal\tES\tES\tES.10\tExtremadura\tExtremadura\t45.5000000\t-73.57\tAmerica/Toronto",
            ],
        )

    def test_timezone_is_optional_and_independent_of_local_tzdb(self):
        zone = "America/Synthetic_Subregion/Synthetic-Zone"
        self.write_cities(
            city(1).rsplit("\t", 2)[0],
            city(2, zone=""),
            city(3, zone=zone),
            city(4, zone="Etc/GMT+5").rsplit("\t", 1)[0],
            city(5, zone="UTC"),
        )
        self.import_successfully("--output", self.output)
        rows = self.output.read_text(encoding="utf-8").splitlines()[5:]
        fields = [row.split("\t") for row in rows]
        self.assertEqual([len(row) for row in fields], [11] * 5)
        self.assertEqual(
            [row[10] for row in fields], ["", "", zone, "Etc/GMT+5", "UTC"]
        )

    def test_invalid_timezones_leave_existing_output(self):
        self.write_cities(city())
        self.import_successfully("--output", self.output)
        previous = self.output.read_bytes()
        for zone in (
            "../UTC",
            "Europe//Paris",
            "/UTC",
            "Europe/",
            " UTC",
            "Café",
            "UTC\x9f",
        ):
            with self.subTest(zone=zone):
                self.write_cities(city(3, zone=zone))
                result = self.run_importer("--output", self.output)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("cities1000.txt:1: invalid IANA timezone", result.stderr)
                self.assertEqual(self.output.read_bytes(), previous)

    def test_controls_in_unused_columns_are_ignored(self):
        self.write_cities(city().replace("Alternate name", "Alternate\x9fname"))
        self.import_successfully("--output", self.output)
        self.assertIn("Montréal", self.output.read_text(encoding="utf-8"))

    def test_default_output_uses_only_absolute_xdg_paths(self):
        self.write_cities(city())
        xdg = self.root / "xdg"
        home = self.root / "home"
        suffix = Path("mystarceiling/locations/places.tsv")
        for value, expected in ((str(xdg), xdg), ("relative", home / ".local/share")):
            with self.subTest(xdg=value):
                env = dict(os.environ, XDG_DATA_HOME=value, HOME=str(home))
                self.import_successfully(env=env)
                self.assertTrue((expected / suffix).is_file())
        self.assertFalse((self.root / "relative").exists())

    def test_invalid_sources_leave_existing_output(self):
        self.write_cities(city())
        self.import_successfully("--output", self.output)
        previous = self.output.read_bytes()
        for malformed, message in (
            (city(lon="-73.58"), "conflicting records for 2"),
            (city(zone="UTC"), "conflicting records for 2"),
            (city(3, lat="90.00000000000000001"), "latitude out of range"),
            (city(3, lon="NaN", cc=""), "invalid longitude"),
            (city(3, cc="", admin="bad code"), "invalid admin1 code"),
            (city(0), "invalid GeoNames ID"),
            (city(3, name="Unsafe\x00name"), "unsafe TSV character"),
            ("3\tTruncated", "unexpected column count"),
        ):
            with self.subTest(message=message):
                self.write_cities(city(), malformed)
                result = self.run_importer("--output", self.output)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(f"cities1000.txt:2: {message}", result.stderr)
                self.assertEqual(self.output.read_bytes(), previous)
                self.assertEqual(list(self.output.parent.iterdir()), [self.output])

    def test_missing_expected_archive_member_fails(self):
        self.write_cities(city(), member="nested/cities1000.txt")
        result = self.run_importer("--output", self.output)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("expected exactly one cities1000.txt member", result.stderr)
        self.assertFalse(self.output.exists())

    def test_replace_failure_cleans_up_temporary_sibling(self):
        self.write_cities(city())
        self.output.parent.mkdir()
        self.output.write_bytes(b"previous data")
        with patch.object(Path, "replace", side_effect=OSError("replace failed")):
            with self.assertRaisesRegex(OSError, "replace failed"):
                prepare_places.prepare_places(self.source, self.output)
        self.assertEqual(self.output.read_bytes(), b"previous data")
        self.assertEqual(list(self.output.parent.iterdir()), [self.output])
