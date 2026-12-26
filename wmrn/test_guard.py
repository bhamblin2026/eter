from schema_guard import inspect
from pathlib import Path
import sqlite3, subprocess, tempfile, unittest
from contextlib import closing

class Guard(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name)/"station #1.db"

    def run_sql(self, sql):
        with closing(sqlite3.connect(self.path)) as db:
            db.executescript(sql)

    def test_legacy(self):
        sql = subprocess.check_output(["git","show","406b7997d990870d60335a663405726c442a14da:schema.sql"]).decode()
        self.run_sql(sql)
        before = self.path.read_bytes()
        self.assertEqual(inspect(self.path), "legacy-wmrn-33")
        self.assertEqual(before, self.path.read_bytes())
        self.run_sql("PRAGMA user_version=42")
        self.assertEqual(inspect(self.path), "unknown")

    def test_native(self):
        self.run_sql(Path("schema.sql").read_text())
        self.assertEqual(inspect(self.path), "native-markers-42")
        self.run_sql("PRAGMA user_version=33")
        self.assertEqual(inspect(self.path), "native-markers-33")
        self.run_sql("CREATE TABLE playlist_versions_v1(id INTEGER)")
        self.assertEqual(inspect(self.path), "partial-history")

    def test_invalid(self):
        with self.assertRaises(FileNotFoundError):
            inspect(self.path)
        self.assertFalse(self.path.exists())
        self.path.write_bytes(b"invalid")
        with self.assertRaises(sqlite3.Error):
            inspect(self.path)
        for suffix in ("-wal","-shm","-journal"):
            side = Path(str(self.path)+suffix)
            side.touch()
            with self.assertRaises(ValueError):
                inspect(self.path)
            side.unlink()

if __name__ == "__main__":
    unittest.main()
