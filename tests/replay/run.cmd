@echo off
setlocal
set "root=%~dp0..\.."
powershell.exe -NoProfile -Command "$s=Get-Content -Raw -LiteralPath (Join-Path $env:root 'src/engine/BSScript/Internal/VirtualMachine.cpp'); $i=$s.IndexOf('if (action == OP_REPLAY_VOID)'); $j=$s.IndexOf('call.Start(OP_NATIVE_CALL',$i); if ($i -lt 0 -or $j -le $i) {exit 1}; [IO.File]::WriteAllText((Join-Path (Get-Location) 'Replay.inc'), $s.Substring($i,$j-$i).TrimEnd().TrimEnd([char]125))" || exit /b 1
cl /nologo /std:c++20 /I. /I"%~dp0sdk" /W4 /WX /MT /EHsc /GR /O2 "%~dp0ReplayTests.cpp" "%root%\src\profile\Profiler.cpp" "%root%\src\profile\Lifecycle.cpp" "%root%\src\profile\Control.cpp" /Fe:ReplayTests.exe || exit /b 1
ReplayTests.exe || exit /b 1
