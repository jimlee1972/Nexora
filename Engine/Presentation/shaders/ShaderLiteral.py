"""Bound the UTF-8 payload of embedded C++ shader literals."""


def shader_literal(source: str, tag: str) -> str:
    # MSVC limits individual literals to 16,380 bytes. Adjacent literals
    # concatenate without inserting bytes or changing shader line numbers.
    if f'){tag}"' in source:
        raise ValueError('Generated source contains the raw-string delimiter')
    chunks = []
    current = ''
    for line in source.splitlines(keepends=True):
        if len((current + line).encode('utf-8')) > 12000:
            chunks.append(current)
            current = ''
        # Even a single long generated line must fit (at most four bytes per character).
        while len(line.encode('utf-8')) > 12000:
            chunks.append(line[:3000])
            line = line[3000:]
        current += line
    chunks.append(current)
    return '\n'.join(f'R"{tag}({chunk}){tag}"' for chunk in chunks)
