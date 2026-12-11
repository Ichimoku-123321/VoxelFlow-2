#!/usr/bin/env python3
import json, sqlite3, sys

jsonl_path = sys.argv[1] if len(sys.argv) > 1 else "vf_ai_telemetry.jsonl"
db_path    = sys.argv[2] if len(sys.argv) > 2 else "voxelflow_ai.db"

rows = []
with open(jsonl_path) as f:
    for line in f:
        s = line.strip()
        if not s.endswith("}"):
            continue
        try:
            d = json.loads(s)
            d.setdefault("fall_saved", 0)
            rows.append(d)
        except json.JSONDecodeError:
            continue

conn = sqlite3.connect(db_path)
cur = conn.cursor()
cur.execute("DROP TABLE IF EXISTS bouts")
cur.execute("""
CREATE TABLE bouts (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    gen INTEGER, seed INTEGER, fitness REAL,
    stam_a REAL, mana_a REAL,
    melee_hits INTEGER, ranged_hits INTEGER, magic_hits INTEGER,
    blocks INTEGER, parries INTEGER, clashes INTEGER,
    fire_cured INTEGER, fall_saved INTEGER, win INTEGER
)""")
cur.execute("CREATE INDEX idx_bouts_gen ON bouts(gen)")
cur.execute("CREATE INDEX idx_bouts_win ON bouts(win)")
cur.executemany(
    """INSERT INTO bouts(gen, seed, fitness, stam_a, mana_a, melee_hits, ranged_hits, magic_hits, blocks, parries, clashes, fire_cured, fall_saved, win)
       VALUES (:gen, :seed, :fitness, :stam_a, :mana_a, :melee_hits, :ranged_hits, :magic_hits, :blocks, :parries, :clashes, :fire_cured, :fall_saved, :win)""",
    rows
)
conn.commit()
print(f"Imported {len(rows)} bouts into {db_path}")
for row in cur.execute("SELECT COUNT(*), AVG(fitness), SUM(melee_hits), SUM(ranged_hits), SUM(magic_hits), SUM(blocks), SUM(parries), SUM(clashes), SUM(fire_cured), SUM(fall_saved), SUM(win) FROM bouts"):
    print(f"Summary -> total={row[0]}, avg_fit={row[1]:.2f}, melee={row[2]}, ranged={row[3]}, magic={row[4]}, blocks={row[5]}, parries={row[6]}, clashes={row[7]}, fire_cured={row[8]}, fall_saved={row[9]}, wins={row[10]}")
conn.close()
