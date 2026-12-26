-- Connection-local SQLite projections; no changes to native IDs or assignments.
CREATE TEMP VIEW wmrn_cart_identity AS
WITH counted AS (
 SELECT id,cart_no,version,count(*) OVER(PARTITION BY cart_no,version) AS copies
 FROM main.items
)
SELECT i.id AS item_id,i.cart_no,i.version,
 CASE WHEN i.cart_no=0 THEN 'unassigned'
      WHEN i.cart_no<0 OR i.version<0 THEN 'invalid'
      WHEN i.copies>1 THEN 'duplicate'
      WHEN r.cart_no IS NULL THEN 'unregistered'
      WHEN r.released_at<>0 THEN 'released'
      WHEN r.item_id IS NOT i.id THEN 'conflict'
      ELSE 'verified' END AS cart_state
FROM counted i LEFT JOIN main.cart_numbers r
 ON r.cart_no=i.cart_no AND r.version=i.version;
CREATE TEMP VIEW wmrn_cart_lookup AS
 SELECT cart_no,version,item_id FROM wmrn_cart_identity WHERE cart_state='verified';
CREATE TEMP VIEW wmrn_items AS
 SELECT s.*,c.cart_no AS current_cart_no,c.version AS current_cart_version,
 COALESCE(c.cart_state,'unlinked') AS current_cart_state
 FROM main.items s LEFT JOIN wmrn_cart_identity c ON c.item_id=s.id;
CREATE TEMP VIEW wmrn_carts AS
 SELECT s.*,c.cart_no AS current_cart_no,c.version AS current_cart_version,
 COALESCE(c.cart_state,'unlinked') AS current_cart_state
 FROM main.carts s LEFT JOIN wmrn_cart_identity c ON c.item_id=s.item_id;
CREATE TEMP VIEW wmrn_playlist_entries AS
 SELECT s.*,c.cart_no AS current_cart_no,c.version AS current_cart_version,
 COALESCE(c.cart_state,'unlinked') AS current_cart_state
 FROM main.playlist_entries s LEFT JOIN wmrn_cart_identity c ON c.item_id=s.item_id;
CREATE TEMP VIEW wmrn_saved_playlist_items AS
 SELECT s.*,c.cart_no AS current_cart_no,c.version AS current_cart_version,
 COALESCE(c.cart_state,'unlinked') AS current_cart_state
 FROM main.saved_playlist_items s LEFT JOIN wmrn_cart_identity c ON c.item_id=s.item_id;
CREATE TEMP VIEW wmrn_clock_slots AS
 SELECT s.*,c.cart_no AS current_cart_no,c.version AS current_cart_version,
 COALESCE(c.cart_state,'unlinked') AS current_cart_state
 FROM main.clock_slots s LEFT JOIN wmrn_cart_identity c ON c.item_id=s.item_id;
CREATE TEMP VIEW wmrn_timed_events AS
 SELECT s.*,c.cart_no AS current_cart_no,c.version AS current_cart_version,
 COALESCE(c.cart_state,'unlinked') AS current_cart_state
 FROM main.timed_events s LEFT JOIN wmrn_cart_identity c ON c.item_id=s.item_id;
CREATE TEMP VIEW wmrn_transitions AS
 SELECT s.*,c.cart_no AS current_cart_no,c.version AS current_cart_version,
 COALESCE(c.cart_state,'unlinked') AS current_cart_state
 FROM main.transitions s LEFT JOIN wmrn_cart_identity c ON c.item_id=s.vt_item_id;
CREATE TEMP VIEW wmrn_play_log AS
 SELECT s.*,c.cart_no AS current_cart_no,c.version AS current_cart_version,
 COALESCE(c.cart_state,'unlinked') AS current_cart_state
 FROM main.play_log s LEFT JOIN wmrn_cart_identity c ON c.item_id=s.item_id;
