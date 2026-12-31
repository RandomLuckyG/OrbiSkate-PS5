"""tuning_table.py <tuning_dump output> <tuning_table.inc>: the plugin's table of the game's physics values."""
import sys
K = dict(real='kReal', flag='kFlag', int8='kInt8', int16='kInt16', int32='kInt32', int64='kInt64', curve='kCurve')
rows = {}
for line in open(sys.argv[1], encoding='utf8'):
    name, at, kind, stock = line.rstrip('\n').split('\t')
    assert int(at, 16) not in rows, line
    rows[int(at, 16)] = (name.lower(), kind, stock)
with open(sys.argv[2], 'w', encoding='utf8', newline='\n') as f:
    f.write('// Made by ps5/tuning_table.py from the PS4 game\'s own Gameplay/SkatePhysicsTuning (1.29); do not edit by hand.\n'
            '// {name, offset in the asset, kind, the game\'s own number (a curve: its points)}\nconstexpr Row kTable[] = {\n')
    for at, (name, kind, stock) in sorted(rows.items()):
        v = float(stock)
        f.write(f'    {{"{name}", {at:#x}, {K[kind]}, {v!r}f}},\n')
    f.write('};\n')
print(len(rows), 'values')
