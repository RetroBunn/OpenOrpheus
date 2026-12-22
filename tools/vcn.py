"""Read and change the engine's voice lists (.vcn, docs/formats.md).

Usage:
    python tools/vcn.py list FILE
    python tools/vcn.py set FILE UID COLUMN VALUE [UID COLUMN VALUE ...]

`set` changes a 4-byte column (VCMT, VCSF, VCDP, ...) of the voice whose
VUID is UID, in place. The corpus uses it to give a natural voice the
synthesis method 1 (synthesis from analysis), which only a user's voice
list can ask for. Run it on lists the harness wrote in a folder of its own
(--settings-dir), never on the real Orpheus settings folder.
"""
import struct
import sys


def read(path):
    data = bytearray(open(path, 'rb').read())
    count, = struct.unpack_from('<I', data, 0)
    chunks = {}
    for k in range(count):
        tag = bytes(data[4 + 12 * k: 8 + 12 * k]).decode('ascii', 'replace')
        off, size = struct.unpack_from('<II', data, 8 + 12 * k)
        # VCDP is listed twice; the engine reads both in turn, so the last is the one kept
        chunks.setdefault(tag, []).append((off, size))
    return data, chunks


def voices(data, chunks):
    off, _ = chunks['UNMV'][-1]
    n, = struct.unpack_from('<I', data, off)
    uid_off, _ = chunks['VUID'][-1]
    return n, [struct.unpack_from('<I', data, uid_off + 4 * i)[0] for i in range(n)]


def cmd_list(path):
    data, chunks = read(path)
    n, uids = voices(data, chunks)
    name_off, _ = chunks['VNAM'][-1]
    method_off, _ = chunks['VCMT'][-1]
    for i, uid in enumerate(uids):
        name = bytes(data[name_off + 64 * i: name_off + 64 * (i + 1)]).decode('utf-16le', 'replace').split('\0')[0]
        method, = struct.unpack_from('<i', data, method_off + 4 * i)
        print(f'{uid:#010x}  method {method}  {name}')


def cmd_set(path, triples):
    data, chunks = read(path)
    n, uids = voices(data, chunks)
    for k in range(0, len(triples), 3):
        uid, column, value = int(triples[k], 0), triples[k + 1], int(triples[k + 2], 0)
        if uid not in uids:
            raise SystemExit(f'{path}: no voice {uid:#010x}')
        if column not in chunks:
            raise SystemExit(f'{path}: no column {column}')
        for off, size in chunks[column]:  # every copy of the column
            if size != 4 * n:
                raise SystemExit(f'{path}: {column} is not a column of 4-byte values')
            struct.pack_into('<i', data, off + 4 * uids.index(uid), value)
    open(path, 'wb').write(data)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'list':
        cmd_list(sys.argv[2])
    elif len(sys.argv) >= 6 and sys.argv[1] == 'set' and (len(sys.argv) - 3) % 3 == 0:
        cmd_set(sys.argv[2], sys.argv[3:])
    else:
        raise SystemExit(__doc__)
