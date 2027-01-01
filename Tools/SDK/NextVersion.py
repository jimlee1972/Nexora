"""Plan a Windows SDK patch without modifying Git, release metadata or source files."""
import argparse
import re
import subprocess

PREFIX = 'sdk-2d-windows-x64-v'
MINIMUM = (0, 3, 1)


def next_version(tags):
    versions = []
    for name in tags:
        match = re.fullmatch(PREFIX + r'(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)', name)
        if match:
            versions.append(tuple(map(int, match.groups())))
    major, minor, patch = max(versions, default=(0, 3, 0))
    return '.'.join(map(str, max(MINIMUM, (major, minor, patch + 1))))


def released_version():
    # The release list is authoritative. Failed uploads can leave drafts or orphan tags.
    tags = subprocess.check_output([
        'gh', 'api', '--paginate', 'repos/{owner}/{repo}/releases?per_page=100',
        '--jq', '.[] | select(.draft == false and .prerelease == false) | .tag_name',
    ], text=True, encoding='utf-8', timeout=120).splitlines()
    return next_version(tags)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--expect', help='Reject a stale candidate before creating a tag')
    args = parser.parse_args()
    version = released_version()
    if args.expect and version != args.expect:
        parser.error(f'Expected {version}, got {args.expect}. Rebuild the SDK candidate.')
    print(version)
