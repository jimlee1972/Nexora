"""Check permission ceilings through local reusable workflows, including skipped jobs."""
import argparse
from pathlib import Path

import yaml


LEVELS = {'none': 0, 'read': 1, 'write': 2}


def grant(value):
    if value in ('read-all', 'write-all'):
        return {'*': LEVELS[value.split('-')[0]]}
    if not isinstance(value, dict):
        raise ValueError('permissions must be a mapping, read-all or write-all')
    if any(level not in LEVELS for level in value.values()):
        raise ValueError('permissions contain an unsupported level')
    return {name: LEVELS[level] for name, level in value.items()}


def level(permissions, name):
    return permissions.get(name, permissions.get('*', 0))


def validate_workflows(root):
    directory = root / '.github/workflows'
    # BaseLoader preserves the trigger key "on" instead of interpreting YAML1.1 booleans.
    workflows = {path.relative_to(root).as_posix(): yaml.load(path.read_text(), Loader=yaml.BaseLoader)
                 for path in sorted(directory.iterdir()) if path.suffix in ('.yml', '.yaml')}
    errors = []

    def walk(path, ceiling, chain):
        if path in chain:
            errors.append(' -> '.join((*chain, path)) + ': recursive reusable call')
            return
        workflow = workflows.get(path)
        if not isinstance(workflow, dict):
            errors.append(path + ': local workflow is missing or invalid')
            return
        if chain and 'workflow_call' not in (workflow.get('on') or {}):
            errors.append(path + ': local callee does not expose workflow_call')
            return
        jobs = workflow.get('jobs') or {}
        for name, job in jobs.items():
            context = ' -> '.join((*chain, path)) + f' [{name}]'
            specification = job.get('permissions', workflow.get('permissions'))
            requested = grant(specification) if specification is not None else ceiling
            if requested is not None and ceiling is not None:
                for permission in set(requested) | set(ceiling):
                    if level(requested, permission) > level(ceiling, permission):
                        errors.append(f'{context}: {permission} permission exceeds caller ceiling')
            target = job.get('uses', '')
            if target.startswith('./.github/workflows/'):
                walk(target[2:], requested, (*chain, path))

    entries = [path for path, workflow in workflows.items()
               if isinstance(workflow, dict) and 'workflow_dispatch' in (workflow.get('on') or {})]
    for path in entries:
        # A direct manual entry may grant job permissions; only nested calls impose a ceiling.
        walk(path, None, ())
    return errors, len(entries)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, default=Path.cwd())
    args = parser.parse_args()
    try:
        errors, entries = validate_workflows(args.root)
    except (OSError, ValueError, yaml.YAMLError) as error:
        print(f'FAIL: {error}')
        return 1
    for error in errors:
        print(error)
    if errors:
        return 1
    print(f'PASS: local permission ceilings from {entries} manual entries (including skipped jobs).')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
