@echo off
rem Runs a command with MSVC, Visual Studio's CMake and Ninja, Qt and PDFium. Usage: tools\dev.cmd cmake --preset phase ...
setlocal
set "VS=C:\Program Files\Microsoft Visual Studio\2022\Community"
set "PATH=C:\Program Files (x86)\Microsoft Visual Studio\Installer;C:\Windows\System32;C:\Windows;C:\Windows\System32\Wbem;C:\Windows\System32\WindowsPowerShell\v1.0"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "CM=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%CM%\CMake\bin;%CM%\Ninja;C:\Qt\6.12.1\msvc2022_64\bin;%~dp0..\third_party\pdfium\bin;%PATH%"
%*
exit /b %ERRORLEVEL%
