@echo off
setlocal
rem Run in a VS x64 developer prompt, with a writable scratch directory as cwd.
set "root=%~dp0..\.."
cl /nologo /std:c++20 /W4 /WX /MT /EHsc /O2 /c "%root%\src\profile\Profiler.cpp" "%root%\src\profile\Lifecycle.cpp" "%root%\src\profile\Control.cpp" || exit /b 1
cl /nologo /std:c++20 /W4 /WX /MT /EHsc /O2 "%~dp0Producer.cpp" Profiler.obj Lifecycle.obj Control.obj || exit /b 1
Producer.exe || exit /b 1
cl /nologo /std:c++20 /W4 /WX /MT /EHsc /O2 "%~dp0LifecycleTests.cpp" Profiler.obj Lifecycle.obj Control.obj || exit /b 1
LifecycleTests.exe || exit /b 1
cl /nologo /std:c++20 /W4 /WX /MT /EHsc /O2 "%~dp0ControlTests.cpp" Profiler.obj Lifecycle.obj Control.obj || exit /b 1
ControlTests.exe || exit /b 1
cl /nologo /std:c++20 /W4 /WX /MT /EHsc /O2 "%~dp0AccessTests.cpp" Profiler.obj Lifecycle.obj Control.obj || exit /b 1
AccessTests.exe || exit /b 1
powershell.exe -NoProfile -Command "$s=Get-Content -Raw -LiteralPath (Join-Path $env:root 'src/engine/BSScript/Internal/VirtualMachine.cpp'); $i=$s.IndexOf('control::InstallStacks('); $j=$s.IndexOf('lifecycle::SetResolver(',$i); $a=$s.IndexOf('static bool Checkpoint('); $b=$s.IndexOf('// DIVERGENCE: Both dispatch paths',$a); [IO.File]::WriteAllText((Join-Path (Get-Location) 'StackAdapter.inc'), $s.Substring($a,$b-$a)+'static void Install() {'+$s.Substring($i,$j-$i)+'}')" || exit /b 1
cl /nologo /std:c++20 /I. /W4 /WX /MT /EHsc /O2 "%~dp0StackTests.cpp" Profiler.obj Lifecycle.obj Control.obj || exit /b 1
StackTests.exe || exit /b 1
ml64 /nologo /c /FoSaveFixture.obj "%~dp0SaveFixture.asm" || exit /b 1
cl /nologo /std:c++20 /W4 /WX /MT /EHs /O2 "%~dp0AdmissionTests.cpp" SaveFixture.obj Profiler.obj Lifecycle.obj Control.obj || exit /b 1
AdmissionTests.exe || exit /b 1
link /nologo /DLL /OUT:TestProvider.dll Profiler.obj Lifecycle.obj Control.obj || exit /b 1
cl /nologo /std:c17 /MT /W4 /O2 "%~dp0consumer.c" || exit /b 1
consumer.exe .\TestProvider.dll || exit /b 1
echo PASS: C17 DLL client, x64 ABI 1, 2 and 3 layouts
powershell.exe -NoProfile -Command "$s=Get-Content -Raw -LiteralPath (Join-Path $env:root 'src/engine/BSScript/Internal/VirtualMachine.cpp'); $i=$s.IndexOf('auto invoke = [&]', $s.IndexOf('static IFunction::CallResult ObserveCall')); $j=$s.IndexOf('// DIVERGENCE: Gate both',$i); if (([regex]::Matches($s,'= ObserveCall\(').Count -ne 2) -or $j -le $i) {exit 1}; [IO.File]::WriteAllText((Join-Path (Get-Location) 'EntryAdapter.inc'), $s.Substring($i,$j-$i))" || exit /b 1
cl /nologo /std:c++20 /I. /W4 /WX /MT /EHsc /O2 "%~dp0EntryTests.cpp" Profiler.obj Lifecycle.obj Control.obj || exit /b 1
EntryTests.exe || exit /b 1
