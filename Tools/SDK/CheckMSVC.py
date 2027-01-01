"""Source-only guard for likely MSVC SDK diagnostics. Does not invoke a compiler."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
EXTENSIONS = {'.c', '.cc', '.cpp', '.cxx', '.h', '.hpp', '.hxx', '.inl', '.inc'}
LITERAL = re.compile(
    r'//[^\n]*|/\*.*?\*/|R"(?P<tag>[^\s()\\]{0,16})\((?P<raw>.*?)\)(?P=tag)"'
    r'|"(?P<text>(?:[^"\\\n]|\\.)*)"|\'(?:[^\'\\\n]|\\.)\'', re.S)
BOOL = re.compile(r'\bbool\s+(\w+)\s*(?=[{};,)=])')
OPERAND = re.compile(r'(?<!\|)\|=?\s*(?:\w+\.)*(\w+)\s*;|'
                     r'\b(\w+)\s*\|(?![|=])\s*\([^;\n]*<<')


def findings(source):
    # Mask comments and literals before checking expressions. Keep diagnostic lines.
    issues = []

    def mask(match):
        value = match['raw'] if match['raw'] is not None else match['text']
        if value is not None and len(value.encode('utf-8')) > 16380:
            issues.append((match.start(), 'C2026: check oversized literal'))
        return ' ' + '\n' * match[0].count('\n')

    code = LITERAL.sub(mask, source)
    for pos, message in issues:
        yield source.count('\n', 0, pos) + 1, message
    # Heuristic, not C++ name resolution. Also cover the voice flags declared in headers.
    names = set(BOOL.findall(code))
    for match in OPERAND.finditer(code):
        name = match[1] or match[2]
        if name in names or (match[2] and name in {'loop', 'paused', 'downmix'}):
            yield code.count('\n', 0, match.start()) + 1, f'C4805: check Boolean operand {name}'


def scan():
    count = 0
    problems = []
    for folder in ('Engine', 'Apps', 'Tools'):
        for path in sorted((ROOT / folder).rglob('*')):
            if path.suffix.lower() not in EXTENSIONS or not path.is_file():
                continue
            count += 1
            for line, issue in findings(path.read_text(encoding='utf-8-sig')):
                problems.append(f'{path.relative_to(ROOT)}:{line}: {issue}')
    return count, problems


if __name__ == '__main__':
    count, problems = scan()
    print(f'MSVC source scan: {count} files, {len(problems)} candidates')
    for problem in problems:
        print(problem)
    raise SystemExit(bool(problems))
