param(
    [string]$Toolchain = $env:ARM_GNU_BIN,
    [ValidateRange(1200,115200)][int]$Baud = 9600
)
$ErrorActionPreference = 'Stop'
function Invoke-Arm([string]$Name, [string[]]$Arguments) {
    $exe = "arm-none-eabi-$Name"
    if ($Toolchain) { $exe = Join-Path $Toolchain "$exe.exe" }
    & $exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Name failed ($LASTEXITCODE)" }
}
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Path build -Force | Out-Null
    $target = "build/local-monitor"
    if ($Baud -ne 9600) { $target += "-$Baud" }
    $options = @('-mcpu=cortex-m3','-mthumb','-std=c11','-Os','-Wall','-Wextra','-Werror',
        '-ffreestanding','-fno-builtin','-ffunction-sections','-fdata-sections','-nostdlib',
        "-DHC05_BAUD=$($Baud)u",'-T','stm32f103ze.ld',"-Wl,--gc-sections,-Map=$target.map")
    $sources = @('startup.c','board.c','control.c','eeprom.c','guide_tft.c','dashboard.c','main.c')
    Invoke-Arm 'gcc' ($options + $sources + @('-lgcc','-o',"$target.elf"))
    Invoke-Arm 'objcopy' @('-O','binary',"$target.elf","$target.bin")
    Invoke-Arm 'objcopy' @('-O','ihex',"$target.elf","$target.hex")
    Invoke-Arm 'size' @("$target.elf")
} finally { Pop-Location }
