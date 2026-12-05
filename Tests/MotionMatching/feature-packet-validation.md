# NXMF1 portable motion feature packets

Selected cloud reference accepted ✅ at `58960fe6b0f368c6228e10c11aa66bee8e768207` in
[manual Action 47512838567](https://github.com/jimlee1972/Nexora/actions/runs/47512838567): 398 regular plus 242 focused, 640 required executions, zero selected
skips/failures/errors. Eight CPU profiles passed model/limits and independent separate-process
file/264-byte Python CRC/FNV oracles. Both regular Linux clients passed loaded-table 2048 real
character/physics replay. Headless stripping and ten two-source matching/12 character graphs passed
all four regular profiles; existing GPU regressions/offline Metal remain separate. Ten downloaded
artifact identities and 141 canonical source hashes (30 packet inputs) independently verified in the
[source-bound receipt](../Hardening/motion-feature-packet-native-acceptance-2026-12-05.json). This optional CPU reference format owns feature data and compatibility
metadata; it is not production asset cooking, authentication, motion quality, GPU or full V2-M8 acceptance.
No local native configure/build/test was run. The manually initiated cloud recipes select model,
limits and independent process suites in both regular Linux clients and six Linux/Windows/macOS
focused profiles; both regular clients also select loaded-table/2048-step real character/physics replay.
Headless keeps stripping Animation/PoseSearch/MotionMatching, while actual configured graph proofs
retain the existing two-source module and no reverse dependencies. Accepted total: 640 executions
(398 regular,200 focused native,42 focused macOS CPU/offline Metal). Metal device execution is excluded.

## Wire contract

All integers and IEEE binary32/binary64 fields are little-endian, with no native struct dumps.
The header is64 bytes. Unknown versions refuse, and no trailing bytes are permitted.

| Offset | Type | Field |
| --- | --- | --- |
| 0 | u32 | magic0x464d584e (NXMF) |
| 4 | u32 | version1 |
| 8 | u64 | exact total byte count |
| 16 | u32 | IEEE CRC32 of entire packet, bytes16..19 treated as zero |
| 20 | u32 | reserved0 |
| 24 | u32 | rig joint count1..512 |
| 28 | u32 | source count1..32 |
| 32 | u32 | selected joint count1..32 |
| 36 | u32 | future horizon count0..16 |
| 40 | u32 | nonzero semantic schema version |
| 44 | u32 | sample count1..65536 |
| 48 | f32 | backward derivative seconds[1e-6,1] |
| 52 | u32 | dimensions6×selected+3×horizons, at most240 |
| 56 | u64 | canonical PoseDatabase fingerprint |

Payload order: i32 rig parents; sorted40-byte source descriptors (u64 ID, f64 duration, u64 NPS1
fingerprint, u64 root fingerprint, u32 loop0/1, u32 reserved0); u32 selected joint indices; f32
horizons; f32 weights; canonical samples (u64 clip, f32 time, u64 tags, f32 features). Parents have
one root at0 with parent−1; other parents precede their child. Source IDs are nonzero unique sorted;
durations are finite1e-6..86400. Every source has a record, and each record references an admitted
source/time (nonloop≤duration, loop<duration). Layout/schema/finite/duplicate rules match the baker
and existing PoseDatabase. Noncanonical input sample order/signed zeros are normalized by that
database; Encode emits canonical output. Source descriptors must already be sorted.

Exact size is64+4×rig+40×sources+4×selected+4×horizons+4×dimensions+
samples×(20+4×dimensions). Bounded counts and this equation are checked before payload reads or
allocation. Encode/Load support lowered byte/sample quotas up to hard64MiB/65536 limits. CRC uses
polynomial0xedb88320, initial/final XOR0xffffffff. No timing, claimed bake work, pointers, host padding,
encoded poses, root keys or event tracks appear in the packet.

Source pose identity is FNV-1a64 over complete unchanged NPS1 bytes. Root identity is FNV-1a64 over
u32 encoding1, f64 duration, u32 key count, then (f64 seconds, f32 XYZ) for each key; signed zeros
canonicalize positive. FNV uses seed14695981039346656037 and prime1099511628211 modulo2^64.
Root fingerprints identify key data independent of source lifetime. Events remain a separate playback
contract. CRC/FNV are compatibility checks without signing or authentication; callers control data
provenance and schema/axes/quality semantics. Load cannot prove source correspondence until actual
sources are presented to MatchesSources/BindBaked.

## Selected proof cases

`animation.v2_m8_motion_feature_packet` checks exact canonical roundtrip, source-order independence,
changed rig/poses/root/duration/loop refusal, duplicate IDs, independent event admission, actual
source-matched playback, live-state rollback, teardown ownership and loaded work0. The limits suite
checks every truncated prefix and single-byte corruption in the golden packet, trailing/oversized
input, lowered/hard quotas, recomputed-CRC semantic failures, duplicate keys, source hash admission,
65536-record roundtrip, move and bake/load provenance. Old views survive failed decode.

`animation.v2_m8_motion_feature_packet_process` invokes separate writer and reader executables with
an actual temporary file after the writer exits. An independent Python struct/zlib/FNV oracle checks
all264 golden bytes, including source identities, canonical table and whole-packet CRC. A corrupted
file must fail a fresh reader process. This script executes only through native manual Actions.

`runtime.v2_m8_motion_feature_packet_character` destroys original bake data, consumes the decoded
table through BindBaked and compares the same2048 real matching/character/physics frames with an
independently NPS1-derived table. Existing event/history/streaming hold/collision/no catch-up,
same-tick fencing and query/motor rollback proofs are retained. Two Linux client link modes run it;
focused CPU packet proofs alone do not claim character integration on Windows/macOS.
