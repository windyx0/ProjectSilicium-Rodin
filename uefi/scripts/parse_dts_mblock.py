import re

with open('<USER_HOME>/Downloads/ProjectSilicium/dump/fdt.dts') as f:
    text = f.read()

# Look within reserved-memory block
start = text.find('reserved-memory {')
end = text.find('};', start)
# Wait, reserved-memory has nested brackets
brace_count = 0
in_res = False
res_text = []
for line in text[start:].splitlines():
    brace_count += line.count('{') - line.count('}')
    res_text.append(line)
    if brace_count == 0:
        break

block = '\n'.join(res_text)

# Find all blocks: name { reg = <0x0 0xADDR 0x0 0xLEN>; }
pattern = r'([a-zA-Z0-9_-]+)\s*\{\s*reg\s*=\s*<0x([0-9a-fA-F]+)\s*0x([0-9a-fA-F]+)\s*0x([0-9a-fA-F]+)\s*0x([0-9a-fA-F]+)>;'
mblocks = []
for m in re.finditer(pattern, block):
    name = m.group(1)
    base = (int(m.group(2), 16) << 32) | int(m.group(3), 16)
    size = (int(m.group(4), 16) << 32) | int(m.group(5), 16)
    mblocks.append((base, base + size, size, name))

mblocks.sort(key=lambda x: x[0])
print(f'Found {len(mblocks)} mblocks in fdt.dts:')
for b, e, s, n in mblocks:
    print(f'  0x{b:09x} - 0x{e:09x} ({s/(1024*1024):8.2f} MB): {n}')
