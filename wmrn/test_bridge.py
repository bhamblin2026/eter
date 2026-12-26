"""No database path accepted. Rehearse only the two skipped migration stages."""
import re, sqlite3, subprocess, unittest
from pathlib import Path
from schema_guard import classify, HISTORY

class Bridge(unittest.TestCase):
    def test_bridge(self):
        db = sqlite3.connect(":memory:", isolation_level=None)
        self.addCleanup(db.close)
        db.executescript(subprocess.check_output(["git","show","406b7997d990870d60335a663405726c442a14da:schema.sql"]).decode())
        self.assertEqual(classify(db),"legacy-wmrn-33")
        db.execute("INSERT INTO categories(id,kind,name,color) VALUES(9001,'music','WMRN fixture','#7295B7')")
        source = Path("src/db/Database.cpp").read_text()
        end = source.index("ALTER TABLE clock_slots ADD COLUMN own_only")
        block = source[source.rindex("if (v == 31)",0,end):source.index("if (v == 33)",end)]
        statements = ["".join(re.findall(r'"([^"]*)"',part)) for part in
                      re.findall(r'q[.]exec[(]((?:"[^"]*"\s*)+)[)]',block)]
        steps = [s for s in statements if s.startswith(("CREATE ","INSERT ","DROP ","ALTER "))]
        self.assertEqual(len(steps),9)
        db.execute("PRAGMA foreign_keys=OFF")
        before = list(db.iterdump())
        with self.assertRaises(sqlite3.OperationalError):
            db.execute("BEGIN")
            try:
                for sql in steps:
                    db.execute(sql)
                db.execute(steps[-1])
            finally:
                db.execute("ROLLBACK")
        self.assertEqual(before,list(db.iterdump()))
        db.execute("BEGIN")
        for sql in steps:
            db.execute(sql)
        self.assertEqual(db.execute("PRAGMA foreign_key_check").fetchall(),[])
        db.execute("COMMIT")
        db.execute("PRAGMA foreign_keys=ON")
        self.assertEqual(classify(db),"native-markers-33")
        self.assertEqual(db.execute("SELECT name,color,parent_id FROM categories WHERE id=9001").fetchone(),("WMRN fixture","#7295B7",None))
        self.assertTrue(HISTORY <= {r[0] for r in db.execute("SELECT name FROM sqlite_schema WHERE type='table'")})
        self.assertEqual(db.execute("PRAGMA integrity_check").fetchall(),[("ok",)])

if __name__ == "__main__":
    unittest.main()
