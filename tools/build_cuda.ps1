[CmdletBinding(PositionalBinding = $false)]
param(
    [string]$RepoRoot = "",
    [string]$BuildDir = "build\cu44",
    [ValidateSet("Release", "RelWithDebInfo", "MinSizeRel", "Debug")]
    [string]$Configuration = "Release",
    [string]$Generator = "Ninja Multi-Config",
    [object]$OpenCvAlreadyBuilt = $null,
    [object]$DownloadOrUpdateNeeded = $null,
    [switch]$UseLatestPackages,
    [switch]$OpenBrowserForDownloads,
    [switch]$SkipOpenCvBuild,
    [string]$CudaArchBin = "",
    [string]$OpenCvBuildList = "",
    [ValidateRange(0, 256)]
    [int]$OpenCvMaxCpuCount = 0,
    [switch]$OpenCvCleanBuild,
    [switch]$NonInteractive,
    [switch]$InteractiveCheck,
    [switch]$CheckOnly,
    [switch]$DryRun,
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$ExtraCMakeArgs
)


function Confirm-CompilerCache([string]$dir) {
    $lines = Get-Content -LiteralPath (Join-Path $dir 'CMakeCache.txt')
    foreach ($key in 'CMAKE_C_COMPILER','CMAKE_CXX_COMPILER','CUDA_HOST_COMPILER','CMAKE_CUDA_HOST_COMPILER') {
        $line = $lines | Where-Object { $_.StartsWith($key + ':') } | Select-Object -First 1
        Write-Host "[CHECK] $line"
        if (!$line -or (($line -split '=',2)[1].Replace('\','/') -ne $env:PINNED_CL)) {
            throw "Compiler mismatch: $key. Expected $env:PINNED_CL"
        }
    }
    Write-Host '[OK] MSVC 14.44'
}

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. "$PSScriptRoot\build_common.ps1"
. "$PSScriptRoot\check_build.ps1"

if (-not [string]::IsNullOrWhiteSpace($RepoRoot)) {
    $script:RepoRootOverride = $RepoRoot
}

$pushedLocation = $false
try {
    $repo = Get-RepoRoot
    Push-Location $repo
    $pushedLocation = $true

    $showPrompt = $InteractiveCheck -and !$NonInteractive
    $NonInteractive = $true
    if (!(Initialize-BuildCheck $true $Configuration $showPrompt ([bool]$CheckOnly) ([bool]$OpenBrowserForDownloads))) { exit 2 }
    if ($CheckOnly) { exit 0 }
    $jobs = Get-BuildJobs
    Write-Host "[并行] 自动选择 $jobs 个编译任务"
    $allowDownloads = Resolve-OptionalBoolean -Value $DownloadOrUpdateNeeded -Question "Download or update needed files?" -Default $true -NonInteractive
    $ninja = Ensure-Ninja -AllowDownload:$allowDownloads -DryRun:$DryRun
    Ensure-CoreSourceModules -AllowDownload:$allowDownloads -DryRun:$DryRun

    $resolution = Get-BestCompatibleCudaDependencySet
    if (-not [string]::IsNullOrWhiteSpace($CudaArchBin)) {
        $resolution.CudaArchBin = $CudaArchBin
    }
    $effectiveOpenCvBuildList = $OpenCvBuildList
    if (-not [string]::IsNullOrWhiteSpace($effectiveOpenCvBuildList)) {
        $opencvBuildModules = @($effectiveOpenCvBuildList -split "," | ForEach-Object { $_.Trim() } | Where-Object { $_ })
        $requiredOpenCvModules = @("cudev", "core", "imgproc", "imgcodecs", "videoio", "highgui")
        foreach ($module in $requiredOpenCvModules) {
            if ($opencvBuildModules -notcontains $module) {
                $opencvBuildModules = @($module) + $opencvBuildModules
            }
        }
        $effectiveOpenCvBuildList = ($opencvBuildModules | Select-Object -Unique) -join ","
    }

    if ($OpenCvMaxCpuCount -eq 0) { $OpenCvMaxCpuCount = $jobs }
    if ($OpenCvCleanBuild) { $OpenCvAlreadyBuilt = $false }
    $opencvCudaInstall = Resolve-RepoPath "sunone_aimbot_2\modules\opencv\build\cuda\install"
    $opencvLayout = Get-OpenCvWorldLayout -Root $opencvCudaInstall -Configuration $(if ($Configuration -eq "Debug") {"Debug"} else {"Release"})
    $opencvBuilt = Resolve-OpenCvAlreadyBuilt -Value $OpenCvAlreadyBuilt -Backend "cuda" -Layout $opencvLayout -NonInteractive:$NonInteractive
    if (-not $opencvBuilt -or -not $opencvLayout) {
        if ($SkipOpenCvBuild) {
            throw "CUDA OpenCV layout is missing or invalid: $opencvCudaInstall"
        }


        $opencvGenerator = if ($Generator -eq "Ninja Multi-Config") { "Ninja" } else { $Generator }
        $opencvArgs = @(
            "-Generator", $opencvGenerator,
            "-NinjaPath", $ninja,
            "-Configuration", $Configuration,
            "-CudaPath", $resolution.CudaRoot,
            "-CudaArchBin", $resolution.CudaArchBin,
            "-DisableCuDNN"
        )
        if (-not [string]::IsNullOrWhiteSpace($effectiveOpenCvBuildList)) {
            $opencvArgs += @("-BuildList", $effectiveOpenCvBuildList)
        }
        if ($OpenCvMaxCpuCount -gt 0) {
            $opencvArgs += @("-MaxCpuCount", $OpenCvMaxCpuCount.ToString())
        }
        if (!$allowDownloads) { $opencvArgs += "-SkipDownload" }
        if ($OpenCvCleanBuild) {
            $opencvArgs += "-CleanBuild"
        }
        if ($DryRun) { $opencvArgs += "-DryRun" }
        $psArgs = @(
            "-NoProfile", "-ExecutionPolicy", "Bypass",
            "-File", (Resolve-RepoPath "tools\build_opencv_cuda.ps1")
        ) + $opencvArgs
        Invoke-External "powershell" $psArgs -DryRun:$DryRun
    }

    $buildPath = Resolve-RepoPath $BuildDir
    $resolutionPath = Write-DependencyResolution -Resolution ([pscustomobject]@{
        backend = "cuda"
        compatibilityProfile = $resolution.CompatibilityProfile
        desiredCudaVersion = $resolution.DesiredCudaVersion
        desiredTensorRtVersion = $resolution.DesiredTensorRtVersion
        desiredOpenCvVersion = $resolution.DesiredOpenCvVersion
        generator = $Generator
        configuration = $Configuration
        ninja = $ninja
        cudaRoot = $resolution.CudaRoot
        cudaVersion = $resolution.CudaVersion
        cudaArchBin = $resolution.CudaArchBin
        tensorRtRoot = $resolution.TensorRtRoot
        cudnnRoot = $resolution.CudnnRoot
        useCudnnForOpenCvDnn = $false
        opencvRoot = $opencvCudaInstall
    })
    Write-BuildStep "Dependency resolution written to $resolutionPath" "cuda"

    $cmakeArgs = @(
        "-S", (ConvertTo-CMakePath $repo),
        "-B", (ConvertTo-CMakePath $buildPath),
        "-G", $Generator,
        "-DCMAKE_C_COMPILER:FILEPATH=$env:PINNED_CL",
        "-DCMAKE_CXX_COMPILER:FILEPATH=$env:PINNED_CL",
        "-DCUDA_HOST_COMPILER:FILEPATH=$env:PINNED_CL",
        "-DCMAKE_CUDA_HOST_COMPILER:FILEPATH=$env:PINNED_CL",
        "-DCMAKE_MAKE_PROGRAM=$(ConvertTo-CMakePath $ninja)",
        "-DCUDAToolkit_ROOT=$(ConvertTo-CMakePath $resolution.CudaRoot)",
        "-DAIMBOT_USE_CUDA=ON",
        "-DAIMBOT_TENSORRT_ROOT=$(ConvertTo-CMakePath $resolution.TensorRtRoot)",
        "-DCMAKE_CUDA_FLAGS=--allow-unsupported-compiler",
        "-DCUDA_NVCC_FLAGS=--allow-unsupported-compiler"
    )
    if ($resolution.CudnnRoot) {
        $cmakeArgs += "-DAIMBOT_CUDNN_ROOT=$(ConvertTo-CMakePath $resolution.CudnnRoot)"
    }
    if ($ExtraCMakeArgs) {
        $cmakeArgs += $ExtraCMakeArgs
    }

    Write-BuildStep "Configuring $BuildDir with $Generator" "cuda"
    Invoke-External "cmake" $cmakeArgs -DryRun:$DryRun
        if (-not $DryRun) { Confirm-CompilerCache $buildPath }

    Write-BuildStep "Building $Configuration" "cuda"
    Invoke-External "cmake" @(
        "--build", (ConvertTo-CMakePath $buildPath),
        "--config", $Configuration,
        "--parallel", "$jobs"
    ) -DryRun:$DryRun

    Write-BuildStep "Done: $BuildDir\$Configuration\ai.exe" "cuda"
}
finally {
    if ($pushedLocation) {
        Pop-Location
    }
}
