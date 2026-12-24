@echo off
setlocal

echo Building native Windows SPHIGS 3D Tank...

where gcc >nul 2>nul
if %errorlevel%==0 (
    echo Using gcc...
    gcc -std=gnu89 -O2 -Wall -Wno-unused-variable tank.c sphigs_core.c sphigs_win32.c -lgdi32 -luser32 -lm -o tank.exe
    goto :done
)

where zig >nul 2>nul
if %errorlevel%==0 (
    echo Using zig cc...
    zig cc -std=gnu89 -O2 -Wall -Wno-unused-variable -Wno-return-type tank.c sphigs_core.c sphigs_win32.c -lgdi32 -luser32 -o tank.exe
    goto :done
)

python -m ziglang cc --version >nul 2>nul
if %errorlevel%==0 (
    echo Using python -m ziglang cc...
    python -m ziglang cc -std=gnu89 -O2 -Wall -Wno-unused-variable -Wno-return-type tank.c sphigs_core.c sphigs_win32.c -lgdi32 -luser32 -o tank.exe
    goto :done
)

where cl >nul 2>nul
if %errorlevel%==0 (
    echo Using MSVC cl...
    cl /O2 /Fe:tank.exe tank.c sphigs_core.c sphigs_win32.c user32.lib gdi32.lib
    goto :done
)

echo ERROR: No C compiler found (gcc, zig, or cl).
exit /b 1

:done
if %errorlevel% neq 0 (
    echo Build FAILED!
    exit /b %errorlevel%
)
echo Build succeeded: tank.exe
endlocal
