@echo off
setlocal
if "%ZIG%"=="" set "ZIG=zig"
if "%NYBLE_ZIG_TARGET%"=="" set "NYBLE_ZIG_TARGET=x86_64-windows-gnu"
"%ZIG%" c++ --target=%NYBLE_ZIG_TARGET% %*
