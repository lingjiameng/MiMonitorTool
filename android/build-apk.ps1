#Requires -Version 5.1
<#
.SYNOPSIS
    在 Windows 环境下无 bash/zip 依赖构建显示器伴侣 APK（GProControlBLE.apk）。
#>
param(
    [string]$AndroidSdk = $(if ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } elseif ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { Join-Path $env:LOCALAPPDATA 'Android\Sdk' }),
    [string]$JavaHome   = $(if ($env:JAVA_HOME) { $env:JAVA_HOME } else { 'C:\Program Files\Java\jdk-17.0.1' }),
    [string]$ReleaseVersion = ''
)

$ErrorActionPreference = 'Stop'
$androidDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$repoRoot   = Split-Path -Parent $androidDir

$javac   = Join-Path $JavaHome 'bin\javac.exe'
$jarExe  = Join-Path $JavaHome 'bin\jar.exe'
$keytool = Join-Path $JavaHome 'bin\keytool.exe'
$tools   = Join-Path $AndroidSdk 'build-tools\34.0.0'
$platform = Join-Path $AndroidSdk 'platforms\android-34\android.jar'
$aapt2   = Join-Path $tools 'aapt2.exe'
$d8      = Join-Path $tools 'd8.bat'
$zipalign = Join-Path $tools 'zipalign.exe'
$apksigner = Join-Path $tools 'apksigner.bat'

foreach ($req in @($javac, $jarExe, $keytool, $platform, $aapt2, $d8, $zipalign, $apksigner)) {
    if (-not (Test-Path $req)) { throw "缺少构建依赖: $req" }
}

$assetsSrc = Join-Path $repoRoot 'Assets'
foreach ($j in @('MtkDirectTool.jar', 'VolDirectTool.jar', 'ColorfulLedTool.jar')) {
    if (-not (Test-Path (Join-Path $assetsSrc $j))) { throw "缺少运行时组件: $j" }
}

$webDist = Join-Path $repoRoot 'web\dist'
if (-not (Test-Path (Join-Path $webDist 'index.html'))) {
    throw "缺少 web\dist\index.html，请先在 web 目录执行 npm ci && npm run build"
}

$env:JAVA_HOME = $JavaHome
$env:PATH = "$JavaHome\bin;$env:PATH"

$buildDir    = Join-Path $androidDir 'build'
$keystoreDir = Join-Path $androidDir '.keystore'
New-Item -ItemType Directory -Path $buildDir, $keystoreDir -Force | Out-Null

$work = Join-Path $buildDir ("work_" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path "$work\classes", "$work\dex", "$work\assets\web" -Force | Out-Null

try {
    foreach ($j in @('MtkDirectTool.jar', 'VolDirectTool.jar', 'ColorfulLedTool.jar')) {
        Copy-Item (Join-Path $assetsSrc $j) "$work\assets\" -Force
    }
    Copy-Item "$webDist\*" "$work\assets\web\" -Recurse -Force
    Get-ChildItem "$work\assets\web" -Recurse -Force -Include '.*','*.map' | Remove-Item -Force -ErrorAction SilentlyContinue

    & $aapt2 compile --dir (Join-Path $androidDir 'res') -o "$work\res.zip"
    if ($LASTEXITCODE -ne 0) { throw "aapt2 compile 失败" }

    $linkArgs = @('link', '-I', $platform, '--manifest', (Join-Path $androidDir 'AndroidManifest.xml'), '-A', "$work\assets")
    if ($ReleaseVersion) { $linkArgs += @('--version-name', $ReleaseVersion) }
    $linkArgs += @('-o', "$work\unsigned.apk", "$work\res.zip")
    & $aapt2 @linkArgs
    if ($LASTEXITCODE -ne 0) { throw "aapt2 link 失败" }

    $javaFiles = Get-ChildItem (Join-Path $androidDir 'src\com\gprocontrol\ble') -Filter '*.java' | Select-Object -ExpandProperty FullName
    & $javac --release 17 -encoding UTF-8 -classpath $platform -d "$work\classes" @javaFiles
    if ($LASTEXITCODE -ne 0) { throw "javac 编译失败" }

    & $jarExe cf "$work\classes.jar" -C "$work\classes" .
    if ($LASTEXITCODE -ne 0) { throw "jar 打包失败" }

    & $d8 --release --min-api 34 --lib $platform --output "$work\dex" "$work\classes.jar"
    if ($LASTEXITCODE -ne 0) { throw "d8 转 dex 失败" }

    # 将 classes.dex 注入 unsigned.apk（不依赖外部 zip 命令）
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [System.IO.Compression.ZipFile]::Open("$work\unsigned.apk", [System.IO.Compression.ZipArchiveMode]::Update)
    try {
        $existing = $zip.GetEntry('classes.dex')
        if ($existing) { $existing.Delete() }
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, "$work\dex\classes.dex", 'classes.dex', [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    } finally {
        $zip.Dispose()
    }

    & $zipalign -f 4 "$work\unsigned.apk" "$work\aligned.apk"
    if ($LASTEXITCODE -ne 0) { throw "zipalign 失败" }

    $ksPath = Join-Path $keystoreDir 'gprocontrol.jks'
    if (-not (Test-Path $ksPath)) {
        & $keytool -genkeypair -storetype JKS -keystore $ksPath -storepass android -keypass android -alias gprocontrol -dname 'CN=GProControl BLE' -keyalg RSA -keysize 2048 -validity 10000
        if ($LASTEXITCODE -ne 0) { throw "keytool 生成签名密钥失败" }
    }

    $outApk = Join-Path $buildDir 'GProControlBLE.apk'
    & $apksigner sign --ks $ksPath --ks-pass pass:android --key-pass pass:android --ks-key-alias gprocontrol --out $outApk "$work\aligned.apk"
    if ($LASTEXITCODE -ne 0) { throw "apksigner 签名失败" }

    & $apksigner verify --verbose $outApk
    if ($LASTEXITCODE -ne 0) { throw "apksigner 校验失败" }

    Write-Host "APK 构建成功: $outApk ($((Get-Item $outApk).Length) bytes)" -ForegroundColor Green
} finally {
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}
