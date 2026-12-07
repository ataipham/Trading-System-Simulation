"""Build a read-only SQLite snapshot from BTC/USDT spot trade archives."""

import argparse
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor, as_completed
from contextlib import closing, nullcontext
from dataclasses import dataclass
from datetime import date, datetime, timedelta, timezone
import hashlib
from http.client import IncompleteRead
from pathlib import Path
import re
import sqlite3
import sys
from tempfile import TemporaryDirectory
from time import sleep
from urllib.error import HTTPError, URLError
from urllib.request import urlopen
from zipfile import BadZipFile, ZipFile


SYMBOL = "BTCUSDT"
ARCHIVE_URL = f"https://data.binance.vision/data/spot/daily/trades/{SYMBOL}"
WINDOW_DAYS = 90
MINUTE_US = 60_000_000
DAY_US = 1440 * MINUTE_US
EPOCH = date(1970, 1, 1)
MICROSECOND_CUTOVER = date(2025, 1, 1)
MAX_INTEGER = (1 << 63) - 1
APPLICATION_ID = 0x544C4853  # "TLHS", Trading Lab historical snapshot
SCHEMA_VERSION = 1
SCHEMA = f"""
BEGIN;
PRAGMA application_id = {APPLICATION_ID};
PRAGMA user_version = {SCHEMA_VERSION};

CREATE TABLE dataset_versions (
    utc_date TEXT NOT NULL,
    dataset_version TEXT NOT NULL CHECK (length(dataset_version) = 64),
    symbol TEXT NOT NULL CHECK (symbol = '{SYMBOL}'),
    source_url TEXT NOT NULL,
    PRIMARY KEY (utc_date, dataset_version)
) STRICT, WITHOUT ROWID;

CREATE TABLE recent_days (
    utc_date TEXT NOT NULL PRIMARY KEY,
    dataset_version TEXT NOT NULL,
    FOREIGN KEY (utc_date, dataset_version)
        REFERENCES dataset_versions (utc_date, dataset_version)
) STRICT, WITHOUT ROWID;

CREATE TABLE minute_candles (
    utc_date TEXT NOT NULL,
    dataset_version TEXT NOT NULL,
    minute INTEGER NOT NULL CHECK (minute >= 0 AND minute < 1440),
    open_price INTEGER NOT NULL,
    high_price INTEGER NOT NULL,
    low_price INTEGER NOT NULL CHECK (low_price > 0),
    close_price INTEGER NOT NULL,
    volume INTEGER NOT NULL CHECK (volume > 0),
    first_trade_time_us INTEGER NOT NULL,
    first_trade_id INTEGER NOT NULL CHECK (first_trade_id >= 0),
    CHECK (open_price BETWEEN low_price AND high_price),
    CHECK (close_price BETWEEN low_price AND high_price),
    PRIMARY KEY (utc_date, dataset_version, minute),
    FOREIGN KEY (utc_date, dataset_version)
        REFERENCES dataset_versions (utc_date, dataset_version) ON DELETE CASCADE
) STRICT, WITHOUT ROWID;
COMMIT;
"""


def with_download_retries(operation):
    for attempt in range(3):
        try:
            return operation()
        except HTTPError as error:
            if error.code not in (429, 500, 502, 503, 504) or attempt == 2:
                raise
        except (URLError, ConnectionError, TimeoutError, IncompleteRead):
            if attempt == 2:
                raise
        sleep(2 ** attempt)


def archive_name(day):
    return f"{SYMBOL}-trades-{day.isoformat()}.zip"


@dataclass(frozen=True)
class ArchiveSource:
    directory: Path | None

    def checksum(self, day):
        name = archive_name(day)
        sidecar = name + ".CHECKSUM"

        def read():
            with urlopen(f"{ARCHIVE_URL}/{sidecar}", timeout=30) as response:
                return response.read(4096).decode("ascii")

        if self.directory is not None:
            content = (self.directory / sidecar).read_text(encoding="ascii")
        else:
            content = with_download_retries(read)
        fields = content.split()
        if (len(fields) != 2 or not re.fullmatch(r"[a-fA-F0-9]{64}", fields[0])
                or fields[1].removeprefix("*") != name):
            raise ValueError(f"Invalid checksum sidecar for {name}")
        return fields[0].lower()

    def verified_path(self, day, checksum, temporary):
        name = archive_name(day)
        path = temporary / name

        def copy_archive(source):
            digest = hashlib.sha256()
            with source, path.open("wb") as archive:
                while chunk := source.read(1024 * 1024):
                    archive.write(chunk)
                    digest.update(chunk)
            return digest.hexdigest()

        if self.directory is not None:
            digest = copy_archive((self.directory / name).open("rb"))
        else:
            digest = with_download_retries(lambda: copy_archive(urlopen(f"{ARCHIVE_URL}/{name}", timeout=30)))
        if digest != checksum:
            raise ValueError(f"SHA-256 mismatch for {name}")
        return path


@dataclass(slots=True)
class Candle:
    first: tuple[int, int]
    last: tuple[int, int]
    open_price: int
    high_price: int
    low_price: int
    close_price: int
    volume: int

    def include(self, trade, price, quantity):
        if trade < self.first:
            self.first = trade
            self.open_price = price
        if trade > self.last:
            self.last = trade
            self.close_price = price
        self.high_price = max(self.high_price, price)
        self.low_price = min(self.low_price, price)
        self.volume += quantity


def amount_in_units(value):
    whole, _, fraction = value.partition(b".")
    if not whole.isdigit() or (fraction and not fraction.isdigit()) or len(fraction) > 8:
        raise ValueError(f"Invalid fixed-point amount {value!r}")
    units = int(whole + fraction.ljust(8, b"0"))
    if not 0 < units <= MAX_INTEGER:
        raise ValueError(f"Amount out of range: {value!r}")
    return units


def aggregate_day(path, day):
    """Aggregate in one pass using (timestamp, trade ID) for open and close."""
    start_us = (day - EPOCH).days * DAY_US
    multiplier = 1000 if day < MICROSECOND_CUTOVER else 1
    candles = {}
    member = archive_name(day).removesuffix(".zip") + ".csv"
    with ZipFile(path) as archive, archive.open(member) as trades:
        for row_number, row in enumerate(trades, start=1):
            try:
                trade_id, price, quantity, _, timestamp, _ = row.split(b",", 5)
                if row_number == 1 and trade_id in (b"id", b"tradeId"):
                    continue
                trade_time = int(timestamp) * multiplier
                trade_id = int(trade_id)
                elapsed_us = trade_time - start_us
                if not 0 <= elapsed_us < DAY_US or not 0 <= trade_id <= MAX_INTEGER:
                    raise ValueError("Trade timestamp or ID is outside its allowed range")
                price = amount_in_units(price)
                quantity = amount_in_units(quantity)
            except ValueError as error:
                raise ValueError(f"{member}, row {row_number}: {error}") from error

            minute = elapsed_us // MINUTE_US
            trade = (trade_time, trade_id)
            candle = candles.get(minute)
            if candle is None:
                candles[minute] = Candle(trade, trade, price, price, price, price, quantity)
            else:
                candle.include(trade, price, quantity)
    if not candles:
        raise ValueError(f"No trades in {member}")
    return [
        (minute, candle.open_price, candle.high_price, candle.low_price, candle.close_price,
         candle.volume, *candle.first)
        for minute, candle in sorted(candles.items())
    ]


def prepare_day(source, day, checksum, temporary_directory):
    try:
        with TemporaryDirectory(dir=temporary_directory) as directory:
            archive = source.verified_path(day, checksum, Path(directory))
            return aggregate_day(archive, day)
    except (OSError, ValueError, KeyError, BadZipFile, IncompleteRead) as error:
        raise ValueError(f"Could not prepare {day}: {error}") from error


def date_checksums(source, end_date, workers):
    latest_complete = datetime.now(timezone.utc).date() - timedelta(days=1)
    if end_date is not None:
        if end_date > latest_complete:
            raise ValueError("The end date must be a complete UTC day")
        latest = end_date
        checksum = source.checksum(latest)
    else:
        for offset in range(WINDOW_DAYS):
            latest = latest_complete - timedelta(days=offset)
            try:
                checksum = source.checksum(latest)
                break
            except FileNotFoundError:
                continue
            except HTTPError as error:
                if error.code != 404:
                    raise
        else:
            raise ValueError("No published archive found among the last 90 complete UTC days")

    dates = [latest - timedelta(days=offset) for offset in range(WINDOW_DAYS - 1, -1, -1)]
    with ThreadPoolExecutor(max_workers=workers) as pool:
        checksums = list(pool.map(source.checksum, dates[:-1]))
    return list(zip(dates, [*checksums, checksum], strict=True))


def open_published(path):
    return sqlite3.connect(path.resolve().as_uri() + "?mode=ro", uri=True)


def active_generation(manifest):
    if not manifest.exists():
        return 0  # A standalone snapshot from the first import or an older release.
    # The importer can recover SQLite's journal after an interrupted pointer update.
    with closing(sqlite3.connect(manifest.resolve().as_uri() + "?mode=rw", uri=True)) as database:
        row = database.execute("SELECT generation FROM current_snapshot").fetchone()
        if row is None or row[0] <= 0:
            raise ValueError("Invalid history snapshot generation")
        return row[0]


def publish_generation(staging, output, manifest, generation):
    if generation == 0 and not output.exists():
        staging.replace(output)
        return output

    directory = manifest.parent
    directory.mkdir(exist_ok=True)
    next_generation = generation + 1
    destination = directory / f"{next_generation}.sqlite"
    staging.replace(destination)

    if generation == 0:
        # Readers can start on the standalone snapshot until the entire manifest is ready.
        with TemporaryDirectory(dir=directory) as temporary:
            initial = Path(temporary) / "current.sqlite"
            with closing(sqlite3.connect(initial)) as database, database:
                database.execute(
                    "CREATE TABLE current_snapshot (generation INTEGER NOT NULL CHECK (generation > 0)) STRICT"
                )
                database.execute("INSERT INTO current_snapshot VALUES (?)", (next_generation,))
            initial.replace(manifest)
    else:
        with closing(sqlite3.connect(manifest)) as database, database:
            database.execute("UPDATE current_snapshot SET generation = ?", (next_generation,))
    return destination


def clean_retired_generations(directory, active):
    # Windows keeps files in use by an older reader. Retry on the next import.
    for path in directory.glob("*.sqlite"):
        match = re.fullmatch(r"([1-9][0-9]*)\.sqlite", path.name)
        if match and int(match[1]) < active:
            try:
                path.unlink(missing_ok=True)
            except PermissionError:
                continue
            except OSError as error:
                print(f"Could not remove retired snapshot {path}: {error}", file=sys.stderr)


def validate_schema(database):
    if (database.execute("PRAGMA application_id").fetchone()[0] != APPLICATION_ID
            or database.execute("PRAGMA user_version").fetchone()[0] != SCHEMA_VERSION):
        raise ValueError("Unsupported Trading Lab history snapshot format")


def store_day(database, day, checksum, candles):
    key = (day.isoformat(), checksum)
    with database:
        database.execute("INSERT INTO dataset_versions VALUES (?, ?, ?, ?)",
                         (*key, SYMBOL, f"{ARCHIVE_URL}/{archive_name(day)}"))
        database.executemany(
            "INSERT INTO minute_candles VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            ((*key, *candle) for candle in candles),
        )


def fill_staging_database(database, source, dates, workers, temporary_directory):
    imported = set(database.execute("SELECT utc_date, dataset_version FROM dataset_versions"))
    missing = [(day, checksum) for day, checksum in dates if (day.isoformat(), checksum) not in imported]
    print(f"Preparing {len(missing)} days. Reusing {len(dates) - len(missing)} verified days.", flush=True)
    if not missing:
        return
    with ProcessPoolExecutor(max_workers=min(workers, len(missing))) as pool:
        pending = {
            pool.submit(prepare_day, source, day, checksum, temporary_directory): (day, checksum)
            for day, checksum in missing
        }
        try:
            for task in as_completed(pending):
                day, checksum = pending[task]
                candles = task.result()
                store_day(database, day, checksum, candles)
                print(f"  {day}: verified and stored {len(candles)} candles", flush=True)
        finally:
            for task in pending:
                task.cancel()


def publish_snapshot(output, source, end_date, workers):
    output.parent.mkdir(parents=True, exist_ok=True)
    staging = output.with_name(output.name + ".importing")
    lock_file = output.with_name(output.name + ".lock")
    # SQLite releases this writer lock even if the importer exits unexpectedly.
    with closing(sqlite3.connect(lock_file, timeout=0)) as lock:
        try:
            lock.execute("BEGIN EXCLUSIVE")
        except sqlite3.OperationalError as error:
            if error.sqlite_errorcode != sqlite3.SQLITE_BUSY:
                raise
            raise ValueError(f"Another import is already running for {output}") from error

        dates = date_checksums(source, end_date, workers)
        catalog = [(day.isoformat(), checksum) for day, checksum in dates]
        manifest = output.with_name(output.name + ".snapshots") / "current.sqlite"
        generation = active_generation(manifest)
        active = manifest.parent / f"{generation}.sqlite" if generation else output
        with (closing(open_published(active)) if generation or output.exists() else nullcontext()) as published:
            if published is not None:
                validate_schema(published)
                current = list(published.execute(
                    "SELECT utc_date, dataset_version FROM recent_days ORDER BY utc_date"
                ))
                if current == catalog:
                    clean_retired_generations(manifest.parent, generation)
                    print(f"Snapshot is up to date through {catalog[-1][0]}: {active}")
                    return
            with closing(sqlite3.connect(staging)) as database:
                if database.execute("PRAGMA application_id").fetchone()[0] == 0:
                    if published is None:
                        database.executescript(SCHEMA)
                    else:
                        published.backup(database)
                validate_schema(database)
                database.execute("PRAGMA foreign_keys = ON")
                with TemporaryDirectory(prefix="history-downloads-", dir=output.parent) as temporary:
                    fill_staging_database(database, source, dates, workers, temporary)
                with database:
                    database.execute("DELETE FROM recent_days")
                    database.executemany("INSERT INTO recent_days VALUES (?, ?)", catalog)
                    database.execute(
                        "DELETE FROM dataset_versions WHERE utc_date NOT IN (SELECT utc_date FROM recent_days)"
                    )
        active = publish_generation(staging, output, manifest, generation)
        if active != output:
            clean_retired_generations(manifest.parent, generation + 1)
        print(f"Published {len(catalog)} days from {catalog[0][0]} through {catalog[-1][0]}: {active}")


def main():
    if sys.version_info < (3, 11):
        sys.exit("The history importer requires Python 3.11 or later")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path, help="Path of the SQLite snapshot")
    parser.add_argument("--archives", type=Path, help="Read local ZIP archives and .CHECKSUM files")
    parser.add_argument("--end-date", type=date.fromisoformat, help="Last UTC date, defaulting to the latest published day")
    parser.add_argument("--workers", type=int, default=4, help="Maximum concurrent archive workers (default: 4)")
    options = parser.parse_args()
    if options.workers < 1:
        parser.error("--workers must be positive")
    if options.archives is not None and not options.archives.is_dir():
        parser.error("--archives must be an existing directory")
    try:
        publish_snapshot(options.output.resolve(), ArchiveSource(options.archives), options.end_date, options.workers)
    except (OSError, ValueError, OverflowError, IncompleteRead, sqlite3.Error) as error:
        print(f"Import failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
