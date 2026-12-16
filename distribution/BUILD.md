# Open Papyrus 1.1.1 with Native API 0.3.8

Modified 2026-12-16 from Nightfallstorm/OpenPapyrus f22892e969b03c86c040ea86e4c9bc8a937cbb45. See OpenPapyrus/docs and NOTICE.txt. This source accompanies the experimental Skyrim 1.7.104 x64 build. Use the top-level CMake project. The inner project preserves upstream development settings.

Build with Visual Studio 2026 Community, MSVC x64, CMake and a static release dependency prefix containing spdlog, fmt, DirectXTK and DirectXMath. The archive includes the required sources from Nightfallstorm/CommonLibSSE virtualmachine-re 56bd477145b8503a649f34ceefa05ec46e18d8e1, commonlib-shared def5f6c93db28d20307d8e55a62118fc1c4f0b6c and Xbyak headers. Preserve the relative PapyrusNative and tree directories for the CommonLibSSE include. Use a short working path. In PowerShell set $prefix to the absolute dependency prefix, then run

```powershell
$root = (Get-Location).Path.Replace('\','/')
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 "-DCLIB=$root/fork" "-DCMAKE_PREFIX_PATH=$prefix" "-DFETCHCONTENT_SOURCE_DIR_COMMONLIB_SHARED=$root/commonlib-shared" -DBUILD_TESTS=OFF -DCOMMONLIB_ENABLE_IPO=OFF -DENABLE_SKYRIM_AE=ON -DENABLE_SKYRIM_SE=ON -DENABLE_SKYRIM_VR=OFF -DSKSE_SUPPORT_PATCH_SAFETY=OFF
cmake --build build --config Release --target OpenPapyrus
```

Use build/Release/OpenPapyrus.dll and keep its matching PDB locally. The paired PEX and PSC are in OpenPapyrus/src/script and its source subdirectory. Run OpenPapyrus/tests/profile/run.cmd from an empty scratch directory in an x64 MSVC developer shell. These tests do not initialize the game. The version resource reports upstream 1.1.1.0 and the file description identifies API 0.3.8. Query the actual API capabilities at runtime.

## WaitChain regression suite

Version 0.3.6 integrates wait/wait.patch. Do not apply it again. The changes release caller ownership before initialization waits, reacquire before decoding, release an acquired receiver on either deferral and preserve no-pop returns. Version 0.3.7 adds an optional checked replay field at byte 200 of the ABI 3 table.

From the wait directory run python generate.py and then test.cmd from a Visual Studio 2026 Community shell. The generator extracts the VM paths and CommonLib object methods. It reverses the patch in memory to create the before case. Both executables must exit successfully. The synthetic before case reverses the fork patch only. It does not represent unmodified upstream 1.1.1. The before case expects the cycle and extra pop, while the after case requires completion. The stand-in objects and scheduler do not load the game.

Version 0.3.8 appends capabilities2 at byte 208 of ABI 3. After tests/profile/run.cmd, run tests/profile/bytecode.cmd from the same scratch directory with Python 3 on PATH or set PYTHON to its executable. This exercises the actual interpreter control flow with a stub VM. Run tests/replay/run.cmd for checked replay.
