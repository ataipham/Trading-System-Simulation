"""Exercise the importer CLI and C++ reader using fixed local trade archives."""

from contextlib import closing
from datetime import date, datetime, timedelta, timezone
from decimal import Decimal
import hashlib
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


IMPORTER = Path(__file__).resolve().parents[1] / "tools" / "import_market_history.py"
sys.path.insert(0, str(IMPORTER.parent))
import import_market_history as history

INSPECTOR = Path(sys.argv.pop(1)).resolve()
LATEST = date(2025, 2, 28)
EARLIEST = date(2024, 12, 1)
MILLISECOND_DAY = date(2024, 12, 31)
MICROSECOND_DAY = date(2025, 1, 1)
TRADES = (
    ((10, 4, 10), 1, "100", "0.1"),
    ((10, 4, 50), 2, "105", "0.2"),
    ((10, 5, 0), 3, "102", "0.3"),
    ((10, 7, 0), 5, "104", "0.2"),
    ((10, 7, 0), 4, "103", "0.1"),
)


def unix_seconds(day, time):
    return int(datetime(day.year, day.month, day.day, *time, tzinfo=timezone.utc).timestamp())


def write_archive(directory, day, trades):
    name = f"BTCUSDT-trades-{day}"
    path = directory / f"{name}.zip"
    multiplier = 1_000 if day.year == 2024 else 1_000_000
    rows = [
        f"{trade_id},{price},{quantity},{Decimal(price) * Decimal(quantity):.8f},"
        f"{unix_seconds(day, time) * multiplier},False,True"
        for time, trade_id, price, quantity in trades
    ]
    with ZipFile(path, "w") as archive:
        archive.writestr(ZipInfo(f"{name}.csv"), "\n".join(rows) + "\n", ZIP_DEFLATED)
    checksum = hashlib.sha256(path.read_bytes()).hexdigest()
    path.with_suffix(".zip.CHECKSUM").write_text(f"{checksum}  {path.name}\n", encoding="ascii")
    return path, checksum


class MarketHistoryImport(unittest.TestCase):
    def setUp(self):
        working = TemporaryDirectory(dir=Path.cwd())
        self.addCleanup(working.cleanup)
        self.directory = Path(working.name)
        self.archives = self.directory / "archives"
        self.archives.mkdir()
        self.snapshot = self.directory / "market # history.sqlite"
        self.versions = {}
        for offset in range(90):
            day = EARLIEST + timedelta(days=offset)
            trades = TRADES if day in (MILLISECOND_DAY, MICROSECOND_DAY) else TRADES[:1]
            _, self.versions[day] = write_archive(self.archives, day, trades)

    def import_fixtures(self, end_date=LATEST, *, succeeds=True):
        result = subprocess.run(
            [sys.executable, str(IMPORTER), "--archives", str(self.archives), "--output",
             str(self.snapshot), "--end-date", str(end_date), "--workers", "2"],
            capture_output=True, text=True, timeout=60,
        )
        if succeeds:
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0)
        return result

    def inspect(self, *args, succeeds=True):
        result = subprocess.run(
            [str(INSPECTOR), str(self.snapshot), *map(str, args)],
            capture_output=True, text=True, timeout=10,
        )
        if succeeds:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0)
        return result.stdout.splitlines()

    def read_day(self, day, *version):
        metadata, _, *rows = self.inspect(day, *version)
        return metadata.split("\t"), [tuple(map(int, row.split("\t"))) for row in rows]

    def test_import_and_read_millisecond_and_microsecond_days(self):
        self.import_fixtures()
        latest, *days = self.inspect()
        self.assertEqual(latest, f"Latest UTC date: {LATEST}")
        self.assertEqual([row.split("\t")[:2] for row in days],
                         [[str(day), version] for day, version in self.versions.items()])
        for day in (MILLISECOND_DAY, MICROSECOND_DAY):
            with self.subTest(day=day):
                metadata, candles = self.read_day(day)
                self.assertEqual(metadata[:3], [str(day), self.versions[day], "BTCUSDT"])
                self.assertTrue(metadata[3].endswith(f"BTCUSDT-trades-{day}.zip"))
                midnight_us = unix_seconds(day, (0, 0, 0)) * 1_000_000
                self.assertEqual(candles, [
                    (604, 10_000_000_000, 10_500_000_000, 10_000_000_000, 10_500_000_000,
                     30_000_000, midnight_us + 36_250_000_000, 1),
                    (605, 10_200_000_000, 10_200_000_000, 10_200_000_000, 10_200_000_000,
                     30_000_000, midnight_us + 36_300_000_000, 3),
                    (607, 10_300_000_000, 10_400_000_000, 10_300_000_000, 10_400_000_000,
                     30_000_000, midnight_us + 36_420_000_000, 4),
                ])

    def test_repeat_and_read_an_older_version(self):
        self.import_fixtures()
        original_snapshot = self.snapshot.read_bytes()
        result = self.import_fixtures()
        self.assertIn("Snapshot is up to date", result.stdout)
        self.assertEqual(self.snapshot.read_bytes(), original_snapshot)
        self.assertFalse(self.snapshot.with_suffix(".sqlite.importing").exists())

        day = MICROSECOND_DAY
        day_before = self.read_day(day)
        changed_trades = (((10, 4, 10), 1, "99", "0.1"), *TRADES[1:])
        _, new_version = write_archive(self.archives, day, changed_trades)
        self.import_fixtures()
        metadata, candles = self.read_day(day)
        self.assertEqual(metadata[1], new_version)
        self.assertEqual(candles[0][1], 9_900_000_000)
        self.assertEqual(self.read_day(day, self.versions[day]), day_before)
        self.inspect(day, "unavailable", succeeds=False)

    def test_failed_refresh_preserves_snapshot_and_retry_rolls_the_window(self):
        self.import_fixtures()
        original_snapshot = self.snapshot.read_bytes()
        new_day = LATEST + timedelta(days=1)
        result = self.import_fixtures(new_day, succeeds=False)
        self.assertIn(f"{new_day}.zip.CHECKSUM", result.stderr)
        self.assertEqual(self.snapshot.read_bytes(), original_snapshot)

        archive, new_version = write_archive(self.archives, new_day, TRADES[:1])
        with archive.open("ab") as broken:
            broken.write(b"bad checksum")
        result = self.import_fixtures(new_day, succeeds=False)
        self.assertIn("SHA-256 mismatch", result.stderr)
        self.assertEqual(self.snapshot.read_bytes(), original_snapshot)
        self.assertEqual(self.inspect()[0], f"Latest UTC date: {LATEST}")

        write_archive(self.archives, new_day, TRADES[:1])
        self.import_fixtures(new_day)
        latest, first, *rest = self.inspect()
        self.assertEqual(latest, f"Latest UTC date: {new_day}")
        self.assertEqual(first.split("\t")[0], str(EARLIEST + timedelta(days=1)))
        self.assertEqual(len(rest), 89)
        self.assertEqual(self.read_day(new_day)[0][1], new_version)
        self.inspect(EARLIEST, self.versions[EARLIEST], succeeds=False)

    def test_reader_does_not_create_a_missing_snapshot(self):
        self.inspect(succeeds=False)
        self.assertFalse(self.snapshot.exists())

    def test_publish_while_previous_generations_are_open(self):
        self.import_fixtures()
        tomorrow = LATEST + timedelta(days=1)
        following = tomorrow + timedelta(days=1)
        for day in (tomorrow, following):
            write_archive(self.archives, day, TRADES[:1])

        def latest(connection):
            return connection.execute("SELECT max(utc_date) FROM recent_days").fetchone()[0]

        with closing(history.open_published(self.snapshot)) as original:
            self.import_fixtures(tomorrow)
            self.assertEqual(latest(original), str(LATEST))
            self.assertEqual(self.inspect()[0], f"Latest UTC date: {tomorrow}")
            directory = self.snapshot.with_name(self.snapshot.name + ".snapshots")
            with closing(history.open_published(directory / "current.sqlite")) as manifest:
                generation, = manifest.execute("SELECT generation FROM current_snapshot").fetchone()
            previous = directory / f"{generation}.sqlite"
            with closing(history.open_published(previous)) as reader:
                self.import_fixtures(following)
                self.assertEqual(latest(reader), str(tomorrow))
                self.assertEqual(latest(original), str(LATEST))
                self.assertEqual(self.inspect()[0], f"Latest UTC date: {following}")

        self.assertIn("Snapshot is up to date", self.import_fixtures(following).stdout)
        self.assertFalse(previous.exists())

    def test_local_archive_replaced_after_verification(self):
        day = MICROSECOND_DAY
        source = history.ArchiveSource(self.archives)
        checksum = source.checksum(day)
        parse = history.aggregate_day

        def replace_original_then_parse(verified, utc_day):
            write_archive(self.archives, day, [((10, 4, 10), 1, "101", "0.1")])
            self.assertNotEqual(source.checksum(day), checksum)
            self.assertEqual(hashlib.sha256(verified.read_bytes()).hexdigest(), checksum)
            return parse(verified, utc_day)

        with patch.object(history, "aggregate_day", side_effect=replace_original_then_parse):
            candles = history.prepare_day(source, day, checksum, self.directory)
        self.assertEqual(candles[0][1], 10_000_000_000)  # Original open price of 100.


if __name__ == "__main__":
    unittest.main()
