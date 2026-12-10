@echo off
rem To-do 408's stress test (stress_d3dcompile.c): built beside itself; its output under _work only when run from
rem trials.ps1 (which writes there).
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -no_logo || exit /b 1
cd /d "%~dp0"
if not exist "..\..\_work\c408" mkdir "..\..\_work\c408"
cl /nologo /O2 /W3 /MD /I "..\..\xboxrecomp\src\kernel" stress_d3dcompile.c d3dcompiler.lib /Fo:..\..\_work\c408\ /Fe:..\..\_work\c408\stress_d3dcompile.exe
