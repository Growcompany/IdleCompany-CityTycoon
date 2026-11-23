# Snapshot

- Private source revision: `6725c2c69c84712acf31d14ffbadda8b26bb13ce`
- Snapshot date: `2026-11-23`
- Unreal Engine: `5.4`
- Public source files under `Source/`: `1711`
- Public C++ test source files under `Private/Tests/`: `333`
- Public C++ automation test declarations: `1083`
- Public `GameInstanceSubsystem` domain services: `39`
- Working-tree changes excluded from export: `yes`

Counts are taken from this public tree: every file under `Private/Tests/`, every `IMPLEMENT_*_AUTOMATION_TEST` macro, and every class deriving from `UGameInstanceSubsystem`. By the same method the previous snapshot (private revision `4da187336659282d2eb5b5dd7f90c86e7cf0ec52`, 2026-10-23) had 1510 source files, 246 test files, 779 declarations and 38 subsystems.

The private Azure repository remains the source of truth. This GitHub repository is a one-way, sanitized source snapshot. The committed private revision above was used for the export; uncommitted private changes were excluded.

This update refreshed `Source/`, the two cheat command reference documents under `docs/07_Reference/`, and `Tools/Balance` (the same 59 files as before, taken from the private revision above). The other tools were either unchanged upstream or are kept in their curated public form. For five curated documents (`docs/00_Core/ARCHITECTURE.md`, the camera document, the UI playbook, the typography rules and the capabilities map) upstream changes that did not touch the curated parts were merged in; where they overlapped, the curated public text was kept. The two backend documents are kept as of 2026-10-23 with a dated note, because the private versions contain server-side rules that are not published.

Sanitization applied to `Source/`: four committed PNG diagnostics were excluded because this is a source-only repository; the Firebase service URL in `ChatManagerSubsystem.cpp` was replaced with a portable example; a coupon code literal in `CouponRedeemFlowTests.cpp` was replaced with a sample value; an internal handle in a test message was replaced. Personal paths in `Tools/CityOpt` were replaced in an earlier snapshot, and `Tools/RemoteExec/remote_cmd.py` reads the engine installation from `UE_ROOT`.

Changes since the previous snapshot include moving ranking and city visits from PlayFab to Firebase (the PlayFab client was removed), coupon redemption, the city map, recruitment refunds, the shared gacha odds window and the factory hold-to-boost.

## Runnable tool checks

Checks below were run against this public snapshot on `2026-11-23`.

| Check | Result | Command |
|---|---|---|
| Node balance simulator | 120 passed · 2 failed · 6 conditional skips (128 total) | `node --test "Tools/Balance/test/*.test.js"` |
| Python rendering contracts | 110 passed · 0 failed | `py -3 -m unittest discover -s Tools/MainMapPreview -p "test_*.py"` |
| Cheat command documentation | 128 C++ `Exec` commands match the Markdown and HTML docs | `py -3 Tools/CheatDoc/verify_cheat_docs.py` |

Both balance failures need files that this repository does not publish: the repository coverage check scans the full private tree, and one gacha test reads `Tools/Balance/extract/manifest_src.json` and the real DataTable CSVs. The other 120 cases passed.

C++ automation tests are counted as sources and declarations only. Running them requires the excluded maps, assets and plugins, so this snapshot makes no full-pass claim for them. Build success, runtime success, Editor success and Android on-device success are not used as evidence for one another.
