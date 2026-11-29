param(
    [string]$Versao = "DEV",
    [switch]$SemIniciar
)

$ErrorActionPreference = "Stop"

$project = "D:\PNH_Mission_2.0"
$source = "$project\Source\EDZ_Quests"
$server = "C:\DayZServer-EDZ"

$builder = "D:\SteamLibrary\steamapps\common\DayZ Tools\Bin\AddonBuilder\AddonBuilder.exe"

$target = "$server\@EDZ_Quests\Addons\EDZ_Quests.pbo"

$startServer = "$server\Start_EDZ_Server.bat"
$startClient = "$server\Start_EDZ_Client.bat"

$stamp = Get-Date -Format "yyyyMMdd_HHmmss_fff"

$backup = "$project\Backups\Build_${Versao}_$stamp"
$build = "$project\Build\${Versao}_$stamp"

Clear-Host

Write-Host "========================================" -ForegroundColor Red
Write-Host "       PNH MISSION 2.0 - BUILD TOOL"
Write-Host "========================================" -ForegroundColor Red
Write-Host "Versao: $Versao"

# 1. VALIDAR AMBIENTE

Write-Host "`n=== 1. VALIDANDO AMBIENTE ===" -ForegroundColor Cyan

foreach ($path in @(
    $source,
    "$source\config.cpp",
    $builder,
    $target,
    $startServer,
    $startClient
)) {
    if (!(Test-Path -LiteralPath $path)) {
        throw "Arquivo ou pasta nao encontrado: $path"
    }

    Write-Host "[OK] $path" -ForegroundColor Green
}

$running = Get-Process -Name `
    DayZServer_x64,DayZ_x64,DayZ_BE,DayZDiag_x64 `
    -ErrorAction SilentlyContinue

if ($running) {
    throw "Feche normalmente o servidor e o cliente."
}

# 2. CHECKPOINT COMPLETO

Write-Host "`n=== 2. CRIANDO CHECKPOINT ===" -ForegroundColor Cyan

New-Item -ItemType Directory `
    -Path $backup,$build -Force | Out-Null

robocopy "$source" "$backup\Source" `
    /E /MT:8 /R:1 /W:1 /NFL /NDL /NJH /NJS |
    Out-Null

if ($LASTEXITCODE -ge 8) {
    throw "Falha no backup do codigo-fonte."
}

Copy-Item -LiteralPath $target `
    -Destination "$backup\EDZ_Quests.pbo"

$oldHash = (Get-FileHash -LiteralPath $target).Hash

if ($oldHash -ne (Get-FileHash "$backup\EDZ_Quests.pbo").Hash) {
    throw "Backup do PBO invalido."
}

Write-Host "[OK] Codigo-fonte preservado" -ForegroundColor Green
Write-Host "[OK] PBO anterior preservado" -ForegroundColor Green

# 3. EMPACOTAMENTO

Write-Host "`n=== 3. EMPACOTANDO O MOD ===" -ForegroundColor Cyan

$arguments = @(
    "`"$source`"",
    "`"$build`"",
    "-prefix=EDZ_Quests",
    "-packonly",
    "-clear"
)

$process = Start-Process `
    -FilePath $builder `
    -ArgumentList $arguments `
    -WorkingDirectory (Split-Path $builder) `
    -Wait -PassThru

$pbo = "$build\EDZ_Quests.pbo"

if ($process.ExitCode -ne 0) {
    throw "Addon Builder retornou erro."
}

if (!(Test-Path -LiteralPath $pbo)) {
    throw "PBO nao foi gerado."
}

if ((Get-Item -LiteralPath $pbo).Length -le 0) {
    throw "PBO gerado esta vazio."
}

$newHash = (Get-FileHash -LiteralPath $pbo).Hash

Write-Host "[OK] PBO gerado" -ForegroundColor Green

# 4. INSTALAR PBO

Write-Host "`n=== 4. INSTALANDO PBO ===" -ForegroundColor Cyan

try {
    Copy-Item -LiteralPath $pbo `
        -Destination $target -Force

    $installedHash = (Get-FileHash -LiteralPath $target).Hash

    if ($installedHash -ne $newHash) {
        throw "Hash do PBO instalado divergente."
    }

} catch {

    Copy-Item -LiteralPath "$backup\EDZ_Quests.pbo" `
        -Destination $target -Force

    Write-Host "[ROLLBACK] PBO anterior restaurado." `
        -ForegroundColor Yellow

    throw
}

Write-Host "[OK] PBO instalado e validado" -ForegroundColor Green

# 5. RELATORIO

Write-Host "`n=== 5. RELATORIO DO BUILD ===" -ForegroundColor Cyan

Get-Item -LiteralPath $target |
    Select-Object FullName,Length,LastWriteTime |
    Format-List

Write-Host "SHA256 anterior: $oldHash"
Write-Host "SHA256 atual:    $newHash"

Write-Host "Backup: $backup"
Write-Host "Build:  $build"

if ($oldHash -eq $newHash) {
    Write-Warning "O PBO possui o mesmo hash da versao anterior."
}

if ($SemIniciar) {
    Write-Host "`nBUILD CONCLUIDO SEM INICIAR O JOGO." `
        -ForegroundColor Green
    return
}

# 6. INICIAR SERVIDOR

Write-Host "`n=== 6. INICIANDO SERVIDOR ===" -ForegroundColor Cyan

Start-Process -FilePath $startServer `
    -WorkingDirectory $server

for ($i = 30; $i -gt 0; $i--) {

    Write-Progress `
        -Activity "Inicializando servidor PNH" `
        -Status "$i segundos" `
        -PercentComplete (((30 - $i) / 30) * 100)

    Start-Sleep -Seconds 1
}

Write-Progress `
    -Activity "Inicializando servidor PNH" `
    -Completed

if (!(Get-Process -Name DayZServer_x64,DayZDiag_x64 `
        -ErrorAction SilentlyContinue)) {

    throw "Servidor nao encontrado. Consulte o RPT."
}

Write-Host "[OK] Processo do servidor ativo" -ForegroundColor Green

# 7. INICIAR CLIENTE

Write-Host "`n=== 7. INICIANDO CLIENTE ===" -ForegroundColor Cyan

Start-Process -FilePath $startClient `
    -WorkingDirectory $server

Write-Host "`n========================================" -ForegroundColor Green
Write-Host " BUILD $Versao CONCLUIDO"
Write-Host " VALIDACAO DENTRO DO JOGO PENDENTE"
Write-Host "========================================" -ForegroundColor Green
