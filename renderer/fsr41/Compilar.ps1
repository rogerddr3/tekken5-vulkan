param(
    [Parameter(Mandatory)][string]$Sdk,
    [Parameter(Mandatory)][string]$VulkanHeaders,
    [string]$Compiler = 'clang++',
    [string]$Destino = (Join-Path $PSScriptRoot '../../patches/fsr41')
)
$ErrorActionPreference = 'Stop'
# Sdk points to Kits/FidelityFX. VulkanHeaders contains vulkan/ and vk_video/.
$sdkRoot = (Resolve-Path -LiteralPath $Sdk).Path
$headers = (Resolve-Path -LiteralPath $VulkanHeaders).Path
$dest = [IO.Directory]::CreateDirectory($Destino).FullName
$temp = [IO.Directory]::CreateDirectory((Join-Path $env:TEMP ("tk5-vk-" + [guid]::NewGuid()))).FullName
# Generate structure sizes from exactly the Vulkan headers and platform guards sent to the compiler.
& $Compiler -E -P -x c++ "-I$headers" (Join-Path $headers 'vulkan/vulkan_core.h') -o "$temp/core.i"
if ($LASTEXITCODE) {throw 'Falha ao preparar os tipos do Vulkan.'}
python "$PSScriptRoot/feature_sizes.py" "$temp/core.i" "$temp/feature_sizes.inc"
if ($LASTEXITCODE) {throw 'Falha ao gerar os tamanhos das estruturas Vulkan.'}
& $Compiler "$PSScriptRoot/layer.cpp" -std=c++17 -O2 -static -shared "-I$temp" "-I$sdkRoot" "-I$headers" -o "$temp/tekken_fsr41.dll"
if ($LASTEXITCODE) {throw 'Falha ao compilar a integração com o FSR.'}
foreach ($name in 'amd_fidelityfx_loader_vk.dll','amd_fidelityfx_upscaler_vk.dll') {
    Copy-Item -LiteralPath (Join-Path $sdkRoot "signedbin/$name") -Destination $dest -Force
}
Copy-Item -LiteralPath "$temp/tekken_fsr41.dll","$PSScriptRoot/tekken_fsr41.json" -Destination $dest -Force
