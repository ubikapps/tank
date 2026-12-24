@echo off
setlocal

echo Building WebAssembly SPHIGS 3D Tank (web\tank.wasm)...
if not exist web mkdir web

python -m ziglang cc --version >nul 2>nul
if %errorlevel% neq 0 (
    echo ERROR: python -m ziglang cc not found.
    exit /b 1
)

python -m ziglang cc -target wasm32-wasi -mexec-model=reactor -Os ^
    -std=gnu89 -Wno-unused-variable -Wno-return-type -Wno-implicit-int ^
    -DSPHIGS_RGBA_TOPDOWN ^
    -Dmain=tank_main ^
    tank.c sphigs_core.c sphigs_wasm.c ^
    -o web\tank.wasm

if %errorlevel% neq 0 (
    echo WASM build FAILED!
    exit /b %errorlevel%
)

for %%I in (web\tank.wasm) do echo Build succeeded: web\tank.wasm (%%~zI bytes)
endlocal
