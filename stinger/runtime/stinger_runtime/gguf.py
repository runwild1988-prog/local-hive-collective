"""Read what a GGUF model file says about itself, from its header only: never writes, never loads the weights.

GGUF (llama.cpp's format): b'GGUF', version (2 or 3), tensor count, key/value count, then the key/value pairs. Only the few keys the
model manager needs are kept; big arrays (the tokenizer's 150,000 words) are skipped over without being kept.
"""
import struct

FIXED = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4, 5: 4, 6: 4, 7: 1, 10: 8, 11: 8, 12: 8}      # value type -> bytes
FORMAT = {0: '<B', 1: '<b', 2: '<H', 3: '<h', 4: '<I', 5: '<i', 6: '<f', 7: '<?', 10: '<Q', 11: '<q', 12: '<d'}
STRING, ARRAY = 8, 9
KEEP = ('general.architecture', 'general.name', 'general.size_label', 'general.type', 'general.file_type', 'general.basename',
        'tokenizer.chat_template', 'split.count', 'split.no')
MAX_KEYS, MAX_STRING, MAX_HEADER = 100_000, 64 << 20, 256 << 20
MAX_NESTING = 16                                    # arrays inside arrays in one header


class NotGGUF(ValueError):
    pass


def read(path):
    """{'version', 'tensors', 'keys': {kept key: value}} or NotGGUF. `<architecture>.context_length` is kept too."""
    with open(path, 'rb') as f:
        def take(n):
            b = f.read(n)
            if len(b) != n:
                raise NotGGUF('the file ends in the middle of its header')
            if f.tell() > MAX_HEADER:
                raise NotGGUF('the header is too big to be a model file')
            return b

        def num(fmt):
            return struct.unpack(fmt, take(struct.calcsize(fmt)))[0]

        def string():
            n = num('<Q')
            if n > MAX_STRING:
                raise NotGGUF('a text in the header is too long')
            return take(n).decode('utf-8', 'replace')

        def skip(kind, count=1, depth=0):
            if depth > MAX_NESTING:                     # arrays of arrays: real headers nest one or two deep, never this far
                raise NotGGUF('arrays in the header are nested too deep')
            if kind in FIXED:
                f.seek(FIXED[kind] * count, 1)
            elif kind == STRING:
                for _ in range(count):
                    n = num('<Q')
                    if n > MAX_STRING:
                        raise NotGGUF('a text in the header is too long')
                    f.seek(n, 1)
            elif kind == ARRAY:
                for _ in range(count):
                    inner, n = num('<I'), num('<Q')
                    skip(inner, n, depth + 1)
            else:
                raise NotGGUF(f'unknown value type {kind}')

        if take(4) != b'GGUF':
            raise NotGGUF('not a GGUF file')
        version = num('<I')
        if version not in (2, 3):
            raise NotGGUF(f'GGUF version {version} is not supported')
        tensors, count = num('<Q'), num('<Q')
        if count > MAX_KEYS:
            raise NotGGUF('too many keys in the header')
        keys, arch = {}, None
        for _ in range(count):
            key, kind = string(), num('<I')
            wanted = key in KEEP or (arch and key == f'{arch}.context_length') or key.endswith('.context_length')
            if kind == STRING and wanted:
                keys[key] = string()
            elif kind in FORMAT and wanted:
                keys[key] = num(FORMAT[kind])
            else:
                skip(kind)
            if key == 'general.architecture':
                arch = keys.get(key)
        return {'version': version, 'tensors': tensors, 'keys': keys}


def context_length(meta):
    keys = meta['keys']
    arch = keys.get('general.architecture')
    n = keys.get(f'{arch}.context_length') if arch else None
    if n is None:
        n = next((v for k, v in keys.items() if k.endswith('.context_length')), None)
    return int(n) if isinstance(n, (int, float)) and n > 0 else None


def write(path, keys, tensors=1):
    """A header-only GGUF file with these keys (str, int, bool or float values): for tests."""
    def s(t):
        b = t.encode()
        return struct.pack('<Q', len(b)) + b
    out = [b'GGUF', struct.pack('<IQQ', 3, tensors, len(keys))]
    for k, v in keys.items():
        out.append(s(k))
        if isinstance(v, bool):
            out.append(struct.pack('<I?', 7, v))
        elif isinstance(v, int):
            out.append(struct.pack('<IQ', 10, v) if v >= 0 else struct.pack('<Iq', 11, v))
        elif isinstance(v, float):
            out.append(struct.pack('<If', 6, v))
        elif isinstance(v, list):           # a list of strings, like the tokenizer's words
            out.append(struct.pack('<IIQ', 9, 8, len(v)) + b''.join(s(x) for x in v))
        else:
            out.append(struct.pack('<I', 8) + s(str(v)))
    with open(path, 'wb') as f:
        f.write(b''.join(out))
