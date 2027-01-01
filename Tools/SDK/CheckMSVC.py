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


NARROW = re.compile(
    r'\b(?:U32|(?:Write|Put|Append)U?32)\s*\(\s*(?:\w+(?:\.|->))+'
    r'(?:(?:size|length|size_bytes)\s*\(\s*\)|frame_)\s*\)')
GETENV = re.compile(r'\b(?:getenv|_wgetenv)\s*\(')


def msvc_environment_calls(code):
    # Only exclude branches ruled out by simple Windows/MSVC guards.
    stack = []
    for line, text in enumerate(code.splitlines(), 1):
        directive = re.match(r'\s*#\s*(ifn?def|if|elif|else|endif)\b(.*)', text)
        if directive:
            op, expr = directive.groups()
            if op in ('if', 'ifdef', 'ifndef'):
                condition = re.sub(r'\s+', '', expr)
                if op == 'if':
                    condition = re.sub(r'^(!?)defined\((\w+)\)$', r'\1\2', condition)
                known = condition.lstrip('!') in ('_WIN32', '_MSC_VER')
                stack.append((op != 'ifndef' and not condition.startswith('!')) if known else None)
            elif stack and op == 'endif':
                stack.pop()
            elif stack and op == 'elif':
                stack[-1] = None
            elif stack and stack[-1] is not None:
                stack[-1] = not stack[-1]
        elif False not in stack and GETENV.search(text):
            yield line, 'C4996: use a secure environment lookup on MSVC'


def findings(source, *, sdk=True):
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
    if sdk:
        for match in NARROW.finditer(code):
            yield code.count('\n', 0, match.start()) + 1, 'C4267: check size before writing 32 bits'
        if GETENV.search(code):
            yield from msvc_environment_calls(code)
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
            sdk = 'editor' not in path.relative_to(ROOT).as_posix().lower()
            for line, issue in findings(path.read_text(encoding='utf-8-sig'), sdk=sdk):
                problems.append(f'{path.relative_to(ROOT)}:{line}: {issue}')
    return count, problems


if __name__ == '__main__':
    count, problems = scan()
    print(f'MSVC source scan: {count} files, {len(problems)} candidates')
    for problem in problems:
        print(problem)
    raise SystemExit(bool(problems))
