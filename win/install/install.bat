@echo off
setlocal
set "HERE=%~dp0"
if not exist "%HERE%PureCoreASIO.dll" goto missing
echo Registering PureCore ASIO x64...
regsvr32 /s "%HERE%PureCoreASIO.dll"
if exist "%HERE%PureCoreASIO32.dll" regsvr32 /s "%HERE%PureCoreASIO32.dll"
echo Done.
exit /b 0
:missing
echo ERROR: PureCoreASIO.dll not found
exit /b 1
