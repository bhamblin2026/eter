import sqlite3
from pathlib import Path
db=sqlite3.connect(":memory:")
q=db.execute
db.executescript(Path("schema.sql").read_text())
q("PRAGMA foreign_keys=ON")
before=q("SELECT * FROM main.sqlite_schema").fetchall()
db.executescript(Path("wmrn/global_carts.sql").read_text())
assert before==q("SELECT * FROM main.sqlite_schema").fetchall()
q("INSERT INTO categories(id,kind,name) VALUES(1,'music','fixture')")
for n in range(1,5):
    q("INSERT INTO items(id,category_id,title,file_path,duration_ms,cart_no,version) VALUES(?,1,'same title',?,20000,?,?)",(n,str(n),1490 if n<3 else 0,n-1))
for v in (0,1):
    q("INSERT INTO cart_numbers(cart_no,version,item_id) VALUES(1490,?,?)",(v,v+1))
def lookup():
    return q("SELECT version,item_id FROM wmrn_cart_lookup WHERE cart_no=1490 ORDER BY version").fetchall()
assert lookup()==[(0,1),(1,2)]
for name in ('items','carts','playlist_entries','saved_playlist_items','clock_slots','timed_events','transitions','play_log'):
    q("SELECT current_cart_no,current_cart_version,current_cart_state FROM wmrn_"+name).fetchall()
q("SAVEPOINT audit")
q("UPDATE items SET cart_no=1490,version=0 WHERE id=3")
assert lookup()==[(1,2)]
q("UPDATE cart_numbers SET released_at=123 WHERE version=1")
assert not lookup()
q("ROLLBACK TO audit")
assert lookup()==[(0,1),(1,2)]
q("UPDATE cart_numbers SET item_id=4 WHERE version=0")
assert lookup()==[(1,2)]
q("DELETE FROM cart_numbers WHERE version=1")
assert not lookup()
assert dict(q("SELECT item_id,cart_state FROM wmrn_cart_identity"))=={1:'conflict',2:'unregistered',3:'unassigned',4:'unassigned'}
assert not q("PRAGMA foreign_key_check").fetchall()
print("Cart identity and eight projection checks passed")
