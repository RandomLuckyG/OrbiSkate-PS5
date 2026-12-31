#!/usr/bin/env python3
"""make_starter_save.py <profile.sqlite3> <new player's profile.sqlite3>: assets/starter_profile.sqlite3, the save a new player starts with.

The first file is a played save, the second one the game made for a new player: an item of a mod that not everybody has goes
back to what the game gives in that place. Both outfits get our white tee and white deck.
"""
import json, os, sqlite3, sys

WEAR = {2890690067: 'Own_TopShirt_Gen_TshirtRelaxed_00021', 1711740456: 'Own_DeckGraphic_Gen_Popsicle_00029'}
MODS = ('SPONSD', 'Nike', 'reskate')  # parts of the names of items that come with a mod

played, new, out = sys.argv[1], sys.argv[2], os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'starter_profile.sqlite3')
stock = {}
for (text,) in sqlite3.connect(f'file:{new}?mode=ro', uri=True).execute('SELECT recipes_json FROM cosmetic_loadouts'):
    stock.update({(r['template_key'], i['slot']): i for r in json.loads(text) for i in r['items']})
if os.path.exists(out):
    os.remove(out)
sqlite3.connect(f'file:{played}?mode=ro', uri=True).backup(db := sqlite3.connect(out))
for preset, text in db.execute('SELECT preset_id, recipes_json FROM cosmetic_loadouts').fetchall():
    recipes = json.loads(text)
    for r in recipes:
        for k, item in enumerate(r['items']):
            if any(m.lower() in item['asset'].lower() for m in MODS):
                print(preset, item['asset'], '->', stock[r['template_key'], item['slot']])
                r['items'][k] = stock[r['template_key'], item['slot']]
            if item['slot'] in WEAR:
                r['items'][k] = dict(item, asset=WEAR[item['slot']])
    db.execute('UPDATE cosmetic_loadouts SET recipes_json=? WHERE preset_id=?', (json.dumps(recipes, separators=(',', ':')), preset))
db.execute("DELETE FROM player_settings WHERE name='LastViewedNews'")
db.commit()
db.execute('PRAGMA journal_mode=DELETE')
db.execute('VACUUM')
print(db.execute('PRAGMA integrity_check').fetchone(), db.execute('PRAGMA application_id').fetchone(), db.execute('PRAGMA user_version').fetchone(), os.path.getsize(out))
for (p, t) in db.execute('SELECT preset_id, recipes_json FROM cosmetic_loadouts'):
    print(p, [i['asset'] for r in json.loads(t) for i in r['items'] if i['asset']][:8])
