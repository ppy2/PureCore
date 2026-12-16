@echo off
setlocal
set "HERE=%~dp0"
if exist "%HERE%PureCoreASIO.dll" regsvr32 /s /u "%HERE%PureCoreASIO.dll"
if exist "%HERE%PureCoreASIO32.dll" regsvr32 /s /u "%HERE%PureCoreASIO32.dll"
echo Done.
exit /b 0
