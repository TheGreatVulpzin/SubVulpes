@echo off
rem Choose the CMake generator. Ninja builds in parallel, so it is used when it is available
rem (in the PATH, in the folder %USERPROFILE%\tools\ninja, or in the Python package 'ninja'). Otherwise the build uses NMake.
rem Usage: call tools\cmake_generator.bat <build folder>
rem Sets CMAKE_GEN, and CMAKE_FRESH (--fresh) when the build folder was made with another generator.
set CMAKE_GEN=NMake Makefiles
set CMAKE_FRESH=
where ninja >nul 2>nul && goto have_ninja
if exist "%USERPROFILE%\tools\ninja\ninja.exe" set "PATH=%USERPROFILE%\tools\ninja;%PATH%"
where ninja >nul 2>nul && goto have_ninja
for /f "delims=" %%d in ('python -c "import ninja; print(ninja.BIN_DIR)" 2^>nul') do set "PATH=%%d;%PATH%"
where ninja >nul 2>nul || goto choose
:have_ninja
set CMAKE_GEN=Ninja
:choose
if not exist "%~1\CMakeCache.txt" exit /b 0
findstr /c:"CMAKE_GENERATOR:INTERNAL=%CMAKE_GEN%" "%~1\CMakeCache.txt" >nul || set CMAKE_FRESH=--fresh
exit /b 0
