 # iPlug2 版のビルドの準備（Windows 用。setup.sh と同じことをする）:
#   - サブモジュール（iPlug2、VST3 SDK）を取得する
#   - iPlug2 にパッチ（patches/iPlug2-*.patch）を当てる
#   - iPlug2 が SDK を探す場所（deps/iPlug2/Dependencies/IPlug）に、SDK へのリンクを作る
#     VST3 SDK は deps/vst3sdk、VST2 SDK はリポジトリ内の vstsdk2.4 を使う
#     シンボリックリンクは管理者権限か開発者モードが要るので、ディレクトリのジャンクションを使う
#
# 使い方（PowerShell で）:  powershell -ExecutionPolicy Bypass -File iplug\setup.ps1
$ErrorActionPreference = "Stop"

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent $here

git -C $root submodule update --init iplug/deps/iPlug2 iplug/deps/vst3sdk
if ($LASTEXITCODE -ne 0) { throw "submodule update failed" }
git -C (Join-Path $here "deps/vst3sdk") submodule update --init pluginterfaces base public.sdk cmake
if ($LASTEXITCODE -ne 0) { throw "vst3sdk submodule update failed" }

# iPlug2 へのパッチを当てる。当て済みなら何もしない
$iplug2 = Join-Path $here "deps/iPlug2"
# Get-ChildItem (Join-Path $here "patches") -Filter "iPlug2-*.patch" | ForEach-Object {
#     git -C $iplug2 apply --reverse --check $_.FullName 2>$null
#     if ($LASTEXITCODE -eq 0) {
#         Write-Host "already applied: $($_.Name)"
#     } else {
#         git -C $iplug2 apply $_.FullName
#         if ($LASTEXITCODE -ne 0) { throw "failed to apply $($_.Name)" }
#         Write-Host "applied: $($_.Name)"
#     }
# }

# VST3_SDK と VST2_SDK のフォルダは iPlug2 にあり（README だけが入っている）、その中に SDK の各フォルダへのジャンクションを作る
function New-SdkLink($link, $target) {
    if (Test-Path $link) {
        $item = Get-Item $link -Force
        if ($item.LinkType) { $item.Delete() } else { throw "$link exists and is not a link" }
    }
    New-Item -ItemType Junction -Path $link -Target $target | Out-Null
}

$deps = Join-Path $iplug2 "Dependencies/IPlug"
foreach ($d in @("base", "pluginterfaces", "public.sdk")) {
    New-SdkLink (Join-Path $deps "VST3_SDK/$d") (Join-Path $here "deps/vst3sdk/$d")
}
# vstsdk2.4 がなければ VST2 は飛ばす（AU と VST3 だけビルドする）
$hasVst2 = Test-Path (Join-Path $root "vstsdk2.4/pluginterfaces/vst2.x")
if ($hasVst2) {
    foreach ($d in @("pluginterfaces", "public.sdk")) {
        New-SdkLink (Join-Path $deps "VST2_SDK/$d") (Join-Path $root "vstsdk2.4/$d")
    }
} else {
    Write-Host "vstsdk2.4 not found: skipping VST2 (AU and VST3 only)"
}

if (-not (Test-Path (Join-Path $deps "VST3_SDK/pluginterfaces/vst/ivstaudioprocessor.h"))) { throw "VST3 SDK link is broken" }
if ($hasVst2 -and -not (Test-Path (Join-Path $deps "VST2_SDK/pluginterfaces/vst2.x/aeffectx.h"))) { throw "VST2 SDK link is broken" }
Write-Host "ready"
