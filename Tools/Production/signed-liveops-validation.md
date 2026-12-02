# Signed LiveOps validation status

Implementation prepared on main0c1e2a7f, 2026-12-02. **Runtime acceptance has not run.**
The current AGENTS.md required-validation/manual-build policy permits static checks and authorized
commit/push/PR, while builds and native/compiled acceptance require an explicit user-requested
manual GitHub Action. No local configure/build/CTest/packaging or Action dispatch was performed
for this implementation. This is a reviewable reference implementation, not production acceptance.

Completed static checks:

- Python AST parsing of SignedLiveOps.py and TestSignedLiveOps.py without importing/executing them.
- Changed local Markdown-link targets and `git diff --check`.
- Review of fixed crypto arguments, private-file handling, canonical context/action binding,
  SQL transaction/publication boundaries, monotonic generation checks and resource admission.

Authored manual-Action matrix (`build.signed_liveops`, not executed):

| Area | Cases prepared |
| --- | --- |
| Vetted crypto | OpenSSL >=3, RFC8032 public one-byte verification vector, runtime-generated private Ed25519 keys, wrong signature/key/algorithm, unavailable/rejecting backend |
| Policy | Application/channel binding, deploy/rollback key actions, duplicate JSON and strict signed-generation shape |
| Data-only boundary | Actual size/digest matching, validly signed native-magic rejection, portable-path and case-alias rejection |
| Durable activation | SQLite commit, reopen, trigger-injected failure after staging with complete rollback and retry |
| Reader lifecycle | Persistent old/current pins, independent CLI readers, explicit release, drain and shared-blob reclamation |
| Rollback | Explicit healthy acknowledgement, denial for unacknowledged targets, new monotonic signed rollback generation |
| Concurrent processes | Real signer/activator/reader CLIs, two racing activation processes, complete snapshot and high-water preservation |
| Capacity | Unique-payload quota including identical new blobs under multiple paths, 31 normal generation slots with a reserved rollback slot, cleanup followed by further rollback |

The tests generate private keys only in protected temporary directories, never in fixtures or
arguments as key values. The RFC vector contains only public key/signature bytes. Policy public
keys are provisioned independently of received manifests. No private material belongs in the ledger,
logs, Git or Beads. Windows ACL/HSM/key rotation and production key custody require separate host
evidence; this reference supports unencrypted caller-owned Ed25519 PEM files.

Pending manual validation: run the existing manually initiated Build workflow at the feature's
current immutable source, including `build.signed_liveops` and the applicable full preset gates.
Missing OpenSSL CLI or an older/unsupported CLI reports an explicit backend skip (77); configured
provider/algorithm/test failures fail. No success counts or platform executions are claimed here.

The SQLite root is trusted caller-owned local storage. Byte checks do not protect against a
malicious owner or restoring an older high-water database backup. Reader/supervisor cleanup of
persistent tokens, health decisions, external app adapters, fleet transport/rollout, production
availability and key provisioning remain open. Native Cryptography provider selection and module
linkage are unchanged; the tool uses a separately selected OpenSSL executable.
