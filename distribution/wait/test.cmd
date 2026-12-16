@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
cl /nologo /std:c++latest /EHsc /utf-8 /Od before.cpp && before.exe || exit /b 1
cl /nologo /std:c++latest /EHsc /utf-8 /Od after.cpp && after.exe || exit /b 1
