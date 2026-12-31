#!/usr/bin/env python3
"""Prepare MSC's offline place index from three local GeoNames dump files.

Valid city records without a country code are counted and skipped. Identical
prepared rows for one GeoNames ID collapse to one row; conflicting rows fail.
"""

import argparse
from decimal import Decimal, InvalidOperation
import hashlib
from io import BytesIO
import os
from pathlib import Path
import re
import sys
from tempfile import NamedTemporaryFile
from zipfile import BadZipFile, ZipFile


CITY_ARCHIVE = "cities1000.zip"
CITY_MEMBER = "cities1000.txt"
COUNTRIES = "countryInfo.txt"
REGIONS = "admin1CodesASCII.txt"
SOURCE_URL = "https://download.geonames.org/export/dump/"
COUNTRY_CODE = re.compile(r"[A-Z]{2}")
REGION_CODE = re.compile(r"[A-Z]{2}\.\S+")
# Allow historical aliases and Etc/GMT offsets without consulting the local tzdb.
ZONE_COMPONENT = re.compile(r"[A-Za-z0-9._+][A-Za-z0-9._+-]*")
UNSAFE_CHARACTER = re.compile(r"[\x00-\x08\x0a-\x1f\x7f-\x9f\u2028\u2029]")
DECIMAL = re.compile(r"[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?")


def default_output():
    data_home = Path(os.environ.get("XDG_DATA_HOME", ""))
    if not data_home.is_absolute():
        data_home = Path.home() / ".local" / "share"
    return data_home / "mystarceiling" / "locations" / "places.tsv"


def source_rows(stream, filename, widths, *, country_comments=False):
    for line_number, raw in enumerate(stream, 1):
        where = f"{filename}:{line_number}"
        if raw.endswith(b"\n"):
            raw = raw[:-1].removesuffix(b"\r")
        try:
            line = raw.decode("utf-8")
        except UnicodeDecodeError as error:
            raise ValueError(f"{where}: invalid UTF-8") from error
        if country_comments and (not line or line.startswith("#")):
            continue
        fields = line.split("\t")
        if len(fields) not in widths:
            raise ValueError(f"{where}: unexpected column count {len(fields)}")
        yield where, fields


def check_fields(fields, where):
    if any(UNSAFE_CHARACTER.search(field) for field in fields):
        raise ValueError(f"{where}: unsafe TSV character")


def insert_unique(rows, key, value, where):
    if rows.setdefault(key, value) != value:
        raise ValueError(f"{where}: conflicting records for {key}")


def country_names(raw):
    countries = {}
    # The last two columns, neighbours and equivalent FIPS code, may be omitted.
    for where, fields in source_rows(
        BytesIO(raw), COUNTRIES, range(17, 20), country_comments=True
    ):
        code, name = fields[0], fields[4]
        check_fields((code, name), where)
        if not COUNTRY_CODE.fullmatch(code):
            raise ValueError(f"{where}: invalid country code {code!r}")
        insert_unique(countries, code, name.strip() or code, where)
    return countries


def region_names(raw):
    regions = {}
    for where, (code, name, ascii_name, _) in source_rows(BytesIO(raw), REGIONS, (4,)):
        check_fields((code, name, ascii_name), where)
        if not REGION_CODE.fullmatch(code):
            raise ValueError(f"{where}: invalid region code {code!r}")
        insert_unique(regions, code, (name.strip(), ascii_name.strip()), where)
    return regions


def coordinate(text, limit, label, where):
    if not DECIMAL.fullmatch(text):
        raise ValueError(f"{where}: invalid {label} {text!r}")
    try:
        value = Decimal(text)
    except InvalidOperation as error:
        raise ValueError(f"{where}: invalid {label} {text!r}") from error
    if not -limit <= value <= limit:
        raise ValueError(f"{where}: {label} out of range {text!r}")
    if limit == 180 and value == 180:
        return "-180"
    return text


def city_timezone(fields, where):
    zone = fields[17] if len(fields) > 17 else ""
    if zone and any(
        part in (".", "..") or not ZONE_COMPONENT.fullmatch(part)
        for part in zone.split("/")
    ):
        raise ValueError(f"{where}: invalid IANA timezone {zone!r}")
    return zone


def city_row(fields, countries, regions, where):
    raw_id, name, ascii_name = fields[:3]
    latitude, longitude = fields[4:6]
    country, admin1 = fields[8], fields[10]
    check_fields(
        (raw_id, name, ascii_name, latitude, longitude, country, admin1), where
    )
    if not re.fullmatch(r"[0-9]+", raw_id) or not (place_id := int(raw_id)):
        raise ValueError(f"{where}: invalid GeoNames ID {raw_id!r}")
    if not name.strip():
        raise ValueError(f"{where}: missing city name")
    latitude = coordinate(latitude, 90, "latitude", where)
    longitude = coordinate(longitude, 180, "longitude", where)
    timezone = city_timezone(fields, where)
    if re.search(r"\s", admin1):
        raise ValueError(f"{where}: invalid admin1 code {admin1!r}")
    if not country:
        return place_id, None
    if not COUNTRY_CODE.fullmatch(country):
        raise ValueError(f"{where}: invalid country code {country!r}")
    region = f"{country}.{admin1}" if admin1 else ""
    region_name, region_ascii = regions.get(region, ("", ""))
    return place_id, (
        str(place_id),
        name.strip(),
        ascii_name.strip(),
        country,
        countries.get(country, country),
        region,
        region_name,
        region_ascii,
        latitude,
        longitude,
        timezone,
    )


def city_rows(raw, countries, regions):
    places = {}
    skipped = 0
    with ZipFile(BytesIO(raw)) as archive:
        if archive.namelist().count(CITY_MEMBER) != 1:
            raise ValueError(
                f"{CITY_ARCHIVE}: expected exactly one {CITY_MEMBER} member"
            )
        with archive.open(CITY_MEMBER) as stream:
            for where, fields in source_rows(stream, CITY_MEMBER, (17, 18, 19)):
                place_id, row = city_row(fields, countries, regions, where)
                if row is None:
                    skipped += 1
                else:
                    insert_unique(places, place_id, row, where)
    if not places:
        raise ValueError(
            f"{CITY_MEMBER}: no usable places (skipped {skipped} without a country code)"
        )
    return places, skipped


def write_places(output, sources, places):
    output.parent.mkdir(parents=True, exist_ok=True)
    temp = NamedTemporaryFile(
        mode="w", encoding="utf-8", newline="\n", dir=output.parent, delete=False
    )
    temp_path = Path(temp.name)
    try:
        with temp:
            temp.write("MSC_PLACES\t2\n")
            temp.write(
                "# Prepared from GeoNames (https://www.geonames.org/), "
                "CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/)\n"
            )
            for filename, raw in sources.items():
                digest = hashlib.sha256(raw).hexdigest()
                temp.write(f"# {SOURCE_URL}{filename} SHA256 {digest}\n")
            for place_id in sorted(places):
                temp.write("\t".join(places[place_id]) + "\n")
        temp_path.replace(output)
    except BaseException:
        temp_path.unlink(missing_ok=True)
        raise


def prepare_places(source_dir, output):
    sources = {
        name: (source_dir / name).read_bytes()
        for name in (CITY_ARCHIVE, COUNTRIES, REGIONS)
    }
    countries = country_names(sources[COUNTRIES])
    regions = region_names(sources[REGIONS])
    places, skipped = city_rows(sources[CITY_ARCHIVE], countries, regions)
    write_places(output, sources, places)
    return len(places), skipped


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-dir", type=Path, required=True)
    parser.add_argument(
        "--output", type=Path, help="override the default MSC data path"
    )
    args = parser.parse_args(argv)
    try:
        output = args.output if args.output is not None else default_output()
        count, skipped = prepare_places(args.source_dir, output)
    except (OSError, ValueError, BadZipFile, RuntimeError) as error:
        print(f"prepare_places: {error}", file=sys.stderr)
        return 1
    print(f"Wrote {count} places to {output}")
    if skipped:
        print(
            f"Skipped {skipped} GeoNames records without a country code",
            file=sys.stderr,
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
