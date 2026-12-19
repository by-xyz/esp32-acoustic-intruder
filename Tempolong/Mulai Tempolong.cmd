@echo off
cd /d "%~dp0broker"
if not exist node_modules\aedes\package.json call npm.cmd ci --omit=dev --ignore-scripts --no-audit --no-fund
node start.mjs
pause
