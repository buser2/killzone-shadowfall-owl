@echo off
rem Opens the OWL launcher in your web browser instead of its own window.
rem Use it if the launcher window stays black or does not open. Same page, same options,
rem saves and cache. Close the browser tab to close the launcher.
cd /d "%~dp0"
set KZSF_LAUNCHER_UI=browser
start "" "Killzone Shadow Fall OWL.exe"
