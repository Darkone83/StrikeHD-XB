@echo off
setlocal DisableDelayedExpansion
where py.exe >nul 2>&1
if errorlevel 1 goto python
py -3 -B "%~dp0prepare.py" %*
exit /b %errorlevel%
:python
where python.exe >nul 2>&1
if errorlevel 1 goto missing
python -B "%~dp0prepare.py" %*
exit /b %errorlevel%
:missing
echo Install Python 3 and the packages in tools\requirements.txt. See INSTALL.md.
exit /b 1
