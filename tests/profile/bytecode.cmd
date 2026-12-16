@echo off
setlocal
rem Run after run.cmd from the same scratch directory with Python 3 available.
if not defined PYTHON set "PYTHON=python"
"%PYTHON%" "%~dp0BytecodeAdapter.py" || exit /b 1
cl /nologo /std:c++20 /I. /MT /EHsc /O2 "%~dp0BytecodeTests.cpp" Profiler.obj Lifecycle.obj Control.obj || exit /b 1
BytecodeTests.exe || exit /b 1
