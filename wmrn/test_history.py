import sqlite3, pathlib, unittest
root = pathlib.Path(__file__).resolve().parents[1]
schema = (root/'schema.sql').read_text(encoding='utf8')
extension = (root/'wmrn/history-v1.sql').read_text(encoding='utf8')
tables = {'playlist_versions_v1','as_played_context_v1','playout_event_metrics_v1','playlist_outcomes_v1'}

class History(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(':memory:')
        self.addCleanup(self.db.close)
        self.db.executescript(schema)
        self.db.execute('PRAGMA foreign_keys=ON')
    def snapshot(self):
        return list(self.db.iterdump()), self.db.execute('PRAGMA user_version').fetchone()
    def install(self):
        try:
            self.db.executescript('BEGIN;\n'+extension+'\nCOMMIT;')
        except sqlite3.Error:
            self.db.rollback()
            raise
    def test_install(self):
        before=self.snapshot()[1]
        self.install()
        self.assertEqual(before,self.snapshot()[1])
        for t in tables:
            self.db.execute('DELETE FROM '+t+' WHERE 0')
            for fk in self.db.execute('PRAGMA foreign_key_list('+t+')'):
                self.db.execute('SELECT "' + fk[4] + '" FROM '+fk[2]+' LIMIT 0')
                self.assertIn(fk[4],{r[1] for r in self.db.execute('PRAGMA table_info('+fk[2]+')')})
        self.assertFalse(list(self.db.execute('PRAGMA foreign_key_check')))
        self.assertEqual(self.db.execute('PRAGMA integrity_check').fetchone(),('ok',))
    def test_duplicate(self):
        self.install()
        old=self.snapshot()
        with self.assertRaises(sqlite3.OperationalError): self.install()
        self.assertEqual(old,self.snapshot())
    def test_partial(self):
        self.db.execute('CREATE TABLE playlist_outcomes_v1(sentinel TEXT)')
        self.db.execute("INSERT INTO playlist_outcomes_v1 VALUES ('preserve')")
        self.db.commit()
        old=self.snapshot()
        with self.assertRaises(sqlite3.OperationalError): self.install()
        self.assertEqual(old,self.snapshot())
if __name__=='__main__': unittest.main()
