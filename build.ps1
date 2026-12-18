param([string]$Compiler='gcc.exe')
$ErrorActionPreference='Stop'
Push-Location $PSScriptRoot
try {
    if ((& $Compiler -dumpmachine) -notmatch '^i.86-w64-mingw32') { throw 'Use 32-bit MinGW-w64' }
    New-Item -ItemType Directory -Force out | Out-Null
    & $Compiler -O2 -Wall -Wextra -shared -static-libgcc -s -o out/dsound.dll main.c dsound.def '-Wl,--kill-at' -luser32 -lkernel32 -lwinmm -lcomctl32 -lgdi32 -lgdiplus -l:libz.a
    if ($LASTEXITCODE) {throw 'Build failed'}
} finally { Pop-Location }
