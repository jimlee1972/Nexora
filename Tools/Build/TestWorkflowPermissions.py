"""Static workflow regression cases; no Actions dispatch or native execution."""
from pathlib import Path
import tempfile
import unittest

from WorkflowPermissions import validate_workflows


class PermissionTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        (self.root / '.github/workflows').mkdir(parents=True)

    def write(self, name, contents):
        (self.root / '.github/workflows' / name).write_text(contents)

    def chain(self, native):
        self.write('build.yml', '''on: {workflow_dispatch: {}}
jobs:
  cloud:
    permissions: {contents: read}
    uses: ./.github/workflows/cloud.yml
''')
        self.write('cloud.yml', '''on: {workflow_call: {}}
permissions: {contents: read}
jobs:
  native:
    if: false
    uses: ./.github/workflows/native.yml
''')
        self.write('native.yml', native)

    def test_original_skipped_nested_audit_escalation_is_rejected(self):
        self.chain('''on: {workflow_call: {}}
jobs:
  evidence-audit:
    if: false
    permissions: {contents: read, actions: read}
    runs-on: ubuntu-latest
''')
        errors, _ = validate_workflows(self.root)
        self.assertTrue(any('actions permission exceeds caller ceiling' in e for e in errors))
        self.assertTrue(any('[evidence-audit]' in e and 'cloud.yml' in e for e in errors))

    def test_standalone_audit_grant_does_not_raise_native_callers(self):
        self.chain('''on: {workflow_call: {}}
permissions: {contents: read}
jobs:
  native:
    runs-on: ubuntu-latest
''')
        self.write('audit.yml', '''on: {workflow_dispatch: {}}
permissions: {contents: read}
jobs:
  audit:
    permissions: {contents: read, actions: read}
    runs-on: ubuntu-latest
''')
        errors, entries = validate_workflows(self.root)
        self.assertEqual(errors, [])
        self.assertEqual(entries, 2)

    def test_unspecified_callee_permissions_inherit_but_do_not_expand(self):
        self.chain('''on: {workflow_call: {}}
jobs:
  inherited:
    runs-on: ubuntu-latest
''')
        self.assertEqual(validate_workflows(self.root)[0], [])

    def test_workflow_default_cannot_expand_inherited_permission(self):
        self.chain('''on: {workflow_call: {}}
permissions: {contents: write}
jobs:
  write:
    runs-on: ubuntu-latest
''')
        self.assertTrue(any('contents permission exceeds caller ceiling' in e
                            for e in validate_workflows(self.root)[0]))

    def test_read_all_does_not_allow_write_and_empty_grant_allows_none(self):
        self.write('root.yml', '''on: {workflow_dispatch: {}}
permissions: read-all
jobs:
  nested:
    uses: ./.github/workflows/leaf.yml
''')
        for permission, rejected in [('read', False), ('write', True)]:
            self.write('leaf.yml', f'''on: {{workflow_call: {{}}}}
jobs:
  leaf:
    permissions: {{contents: {permission}}}
    runs-on: ubuntu-latest
''')
            self.assertEqual(bool(validate_workflows(self.root)[0]), rejected)
        self.write('leaf.yml', '''on: {workflow_call: {}}
jobs:
  leaf:
    permissions: {}
    runs-on: ubuntu-latest
''')
        self.assertEqual(validate_workflows(self.root)[0], [])

    def test_standalone_only_entry_cannot_be_called_as_reusable(self):
        self.chain('''on: {workflow_dispatch: {}}
jobs:
  audit:
    runs-on: ubuntu-latest
''')
        self.assertTrue(any('does not expose workflow_call' in e
                            for e in validate_workflows(self.root)[0]))

    def test_recursive_call_is_rejected(self):
        self.write('root.yml', '''on: {workflow_dispatch: {}, workflow_call: {}}
jobs:
  recurse:
    uses: ./.github/workflows/root.yml
''')
        self.assertTrue(any('recursive reusable call' in e for e in validate_workflows(self.root)[0]))


if __name__ == '__main__':
    unittest.main()
