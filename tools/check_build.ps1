# Shared by the two Windows launchers. Only change the current process environment.
function Get-BuildJobs {
    try {
        $os = Get-CimInstance Win32_OperatingSystem -ErrorAction Stop
        $freeGB = [double]$os.FreePhysicalMemory / 1MB
        return [int][Math]::Max(1.0, [Math]::Min(8.0, [Math]::Min(
            [Math]::Floor([Environment]::ProcessorCount / 2.0), [Math]::Floor(($freeGB - 2) / 3))))
    } catch { return 1 }
}

function Initialize-BuildTools([bool]$Cuda) {
    $where = Get-VsWherePath
    if (!$where) { return }
    $roots = & $where -products '*' -property installationPath
    foreach ($vs in $roots) {
        $vc = Join-Path $vs 'VC\Auxiliary\Build\vcvarsall.bat'
        if (!(Test-Path -LiteralPath $vc)) { continue }
        $argsVC = 'x64'
        if ($Cuda) {
            if (!(Test-Path -Path (Join-Path $vs 'VC\Tools\MSVC\14.44.*\bin\Hostx64\x64\cl.exe'))) { continue }
            $argsVC += ' -vcvars_ver=14.44'
        }
        $line = 'call "' + $vc + '" ' + $argsVC + ' && set'
        $lines = & cmd.exe /d /s /c $line
        if ($LASTEXITCODE -ne 0) { continue }
        foreach ($entry in $lines) {
            if ($entry -match '^([^=]+)=(.*)$') {
                [Environment]::SetEnvironmentVariable($Matches[1],$Matches[2],'Process')
            }
        }
        $cl = Get-CommandPath cl.exe
        if (!$cl -or ! (Get-CommandPath link.exe)) { return }
        if ($Cuda -and $cl -notlike '*\MSVC\14.44.*\bin\Hostx64\x64\cl.exe') { return }
        $env:PINNED_CL = ConvertTo-CMakePath $cl
        $env:CC = $null
        $env:CXX = $null
        $env:CUDAHOSTCXX = $null
        return $vs
    }
}

function Find-Cuda132 {
    $base = Join-Path $env:ProgramFiles 'NVIDIA GPU Computing Toolkit\CUDA\v13.2'
    foreach ($root in @($base,$env:CUDA_PATH_V13_2,$env:CUDA_PATH)) {
        if (!$root) { continue }
        $nvcc = Join-Path $root 'bin\nvcc.exe'
        if (!(Test-Path -LiteralPath $nvcc -PathType Leaf)) { continue }
        $version = & $nvcc --version | Out-String
        if ($LASTEXITCODE -eq 0 -and $version -match 'release 13\.2\b' -and
            (Test-Path -LiteralPath (Join-Path $root 'include\cuda_runtime.h')) -and
            (Test-Path -LiteralPath (Join-Path $root 'lib\x64\cudart.lib'))) { return $root }
    }
}

function Find-TensorRt1016([string]$Modules) {
    $dirs = Get-ChildItem -LiteralPath $Modules -Directory -Filter 'TensorRT-*' -ErrorAction SilentlyContinue | Sort-Object Name -Descending
    foreach ($dir in $dirs) {
        $missing = @('include\NvInfer.h','include\NvInferVersion.h','include\NvOnnxParser.h',
            'lib\nvinfer_10.lib','lib\nvonnxparser_10.lib','bin\nvinfer_10.dll','bin\nvonnxparser_10.dll') |
            Where-Object { !(Test-Path -LiteralPath (Join-Path $dir.FullName $_) -PathType Leaf) }
        if ($missing) { continue }
        $header = Get-Content -Raw -LiteralPath (Join-Path $dir.FullName 'include\NvInferVersion.h')
        if ($header -match '(?m)^\s*#\s*define\s+(?:NV_TENSORRT_MAJOR|TRT_MAJOR_ENTERPRISE)\s+10\b' -and
            $header -match '(?m)^\s*#\s*define\s+(?:NV_TENSORRT_MINOR|TRT_MINOR_ENTERPRISE)\s+16\b') { return $dir.FullName }
    }
}

function Test-CudaCompiler([string]$Root) {
    $dir = Join-Path ([IO.Path]::GetTempPath()) ('cuda-check-' + [guid]::NewGuid().ToString('N'))
    try {
        New-Item -ItemType Directory -Path $dir | Out-Null
        $source = Join-Path $dir 'check.cu'
        $obj = Join-Path $dir 'check.obj'
        Set-Content -LiteralPath $source -Encoding ASCII -Value @('#include <cuda_runtime.h>', '__global__ void checkKernel() {}')
        & (Join-Path $Root 'bin\nvcc.exe') -ccbin $env:PINNED_CL -c $source -o $obj | Out-Host
        return ($LASTEXITCODE -eq 0 -and (Test-Path -LiteralPath $obj))
    } finally {
        if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
    }
}

function Initialize-BuildCheck {
    param([bool]$Cuda,[string]$Config,[bool]$Interactive,[bool]$CheckOnly,[bool]$OpenPages=$false)
    $issues = New-Object System.Collections.Generic.List[string]
    $urls = New-Object System.Collections.Generic.List[string]
    function Report([string]$Name,$Found,[string]$Hint,[string]$Url) {
        if ($Found) { Write-Host "[通过] $Name  $Found" -ForegroundColor Green; return }
        $issues.Add($Name)
        Write-Host "[缺少或不匹配] $Name" -ForegroundColor Yellow
        Write-Host "  安装或放置位置  $Hint"
        if ($Url) { Write-Host "  下载  $Url"; if (!$urls.Contains($Url)) { $urls.Add($Url) } }
    }
    $repo = Get-RepoRoot
    $modules = Resolve-RepoPath 'sunone_aimbot_2\modules'
    $vsUrl = 'https://visualstudio.microsoft.com/zh-hans/downloads/#acc-2-btn'
    $cudaUrl = 'https://developer.nvidia.com/cuda-13-2-0-download-archive'
    $trtUrl = 'https://developer.nvidia.com/tensorrt/download/10x'
    $vsName = 'Visual Studio C++ x64'
    $vsHint = '在微软网页展开“02 用于 Visual Studio 的工具”，找到“Visual Studio 2026 生成工具”并点击下载。已安装 Build Tools 可在 Visual Studio Installer 选择“修改”。安装到默认位置，勾选“使用 C++ 的桌面开发”。'
    if ($Cuda) {
        $vsName += ' / MSVC 14.44'
        $vsHint += ' 在“单个组件”搜索 14.44，勾选 MSVC v143 x64/x86 生成工具。'
    }
    Write-Host "===== 编译环境检查  $repo ====="
    $vs = Initialize-BuildTools $Cuda
    $compiler = if ($vs) { $env:PINNED_CL } else { $null }
    Report $vsName $compiler $vsHint $vsUrl
    $sdk = if ($vs -and (Get-CommandPath rc.exe) -and (Get-CommandPath mt.exe) -and $env:WindowsSdkDir -and $env:WindowsSDKVersion) {
        $inc = Join-Path $env:WindowsSdkDir ("Include\" + $env:WindowsSDKVersion.TrimEnd('\'))
        if ((Test-Path -LiteralPath "$inc\um\Windows.h") -and (Test-Path -LiteralPath "$inc\cppwinrt\winrt\base.h")) { $inc }
    }
    Report 'Windows SDK（含 C++/WinRT）' $sdk '在 Visual Studio Installer 中添加 Windows 10 或 11 SDK，保留默认安装目录。若编译器也缺少，请先完成上项再复查。' $vsUrl
    $bin = Resolve-RepoPath 'tools\.bin'
    $env:PATH = "$bin;$env:PATH"
    $cmake = Get-CommandPath cmake.exe
    if (!$cmake -and $vs) {
        $cmDir = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
        if (Test-Path -LiteralPath "$cmDir\cmake.exe") { $env:PATH = "$cmDir;$env:PATH"; $cmake = Get-CommandPath cmake.exe }
    }
    if ($cmake) {
        $ver = & $cmake --version | Out-String
        if ($ver -notmatch 'cmake version (\d+\.\d+)' -or [version]$Matches[1] -lt [version]'3.24') { $cmake = $null }
    }
    Report 'CMake 3.24 或更新版本' $cmake '安装 Windows x64 MSI，勾选添加到 PATH；也可在 VS Installer 添加 C++ CMake 工具。' 'https://cmake.org/download/'
    Report 'Ninja' (Get-CommandPath ninja.exe) "解压 ninja-win.zip，将 ninja.exe 放到 $bin" 'https://github.com/ninja-build/ninja/releases'
    $core = Test-CoreSourceModules
    Report 'SimpleIni.h' $core.SimpleIniReady "$modules\SimpleIni.h，建议从完整包恢复" 'https://github.com/brofield/simpleini'
    Report 'serial' $core.SerialReady "$modules\serial 下直接包含 include 和 src，建议从完整包恢复" 'https://github.com/wjwwood/serial'
    $git = Join-Path $bin 'MinGit\cmd\git.exe'
    if (!(Test-Path -LiteralPath $git)) { $git = Get-CommandPath git.exe }
    if ($git) { Write-Host "[通过] Git  $git" } else { Write-Host '[可选] 无 Git，源码完整时不需要。https://git-scm.com/download/win 安装到默认目录并加入 PATH。' }
    $backend = if ($Cuda) { 'cuda\install' } else { 'dml' }
    $cfg = if ($Config -eq 'Debug') { 'Debug' } else { 'Release' }
    $layout = Get-OpenCvWorldLayout -Root "$modules\opencv\build\$backend" -Configuration $cfg
    if ($layout) { Write-Host "[通过] 可复用 OpenCV  $($layout.Root)" }
    if ($Cuda) {
        $cudaRoot = Find-Cuda132
        $trtRoot = Find-TensorRt1016 $modules
        Report 'CUDA Toolkit 13.2' $cudaRoot "选择 Windows x86_64，安装到 $env:ProgramFiles\NVIDIA GPU Computing Toolkit\CUDA\v13.2" $cudaUrl
        Report 'TensorRT 10.16' $trtRoot "下载 Windows x64 CUDA 13.2 ZIP，将 TensorRT-10.16.x 解压到 $modules 下，目录中直接包含 bin、include、lib。请勿多套一层。" $trtUrl
        if (!$layout) {
            foreach ($part in 'opencv','opencv_contrib') {
                $path = "$modules\opencv\src\$part-4.13.0"
                $marker = if ($part -eq 'opencv') { 'CMakeLists.txt' } else { 'modules\cudev\CMakeLists.txt' }
                Report "$part 4.13.0" (Test-Path -LiteralPath "$path\$marker") "将源码 ZIP 解压至 $path，优先从本包恢复以保留 .cache。" "https://github.com/opencv/$part/archive/refs/tags/4.13.0.zip"
            }
        }
    } else {
        if (!(Get-CommandPath nuget.exe)) { Write-Host "[自动下载] NuGet CLI  https://www.nuget.org/downloads  放到 $bin\nuget.exe" }
        Write-Host "[联网还原] DirectML 和 ONNX Runtime  https://www.nuget.org/  还原到 $repo\packages"
        if (!$layout) { Write-Host "[自动准备] OpenCV Windows  https://github.com/opencv/opencv/releases/tag/4.13.0  安装文件放到 $modules\_downloads\opencv-4.13.0-windows.exe" }
    }
    if ($issues.Count) {
        Write-Host "共有 $($issues.Count) 项未通过。安装完成后重新运行同一个 BAT。"
        if ($urls.Count -and !$CheckOnly -and ($OpenPages -or ($Interactive -and (Read-Host '输入 Y 打开所缺组件的下载页面，回车退出') -eq 'Y'))) {
            foreach ($url in $urls) { Start-Process $url }
        }
        return $false
    }
    if ($Cuda) {
        $env:CUDA_PATH = $cudaRoot
        $env:PATH = "$cudaRoot\bin;$env:PATH"
        $env:SUN_TRT_ROOT = $trtRoot
        if (!(Test-CudaCompiler $cudaRoot)) {
            Write-Host "CUDA 测试编译失败，请检查上方错误。修复 MSVC 14.44 和 CUDA 13.2 后重试。$vsUrl  $cudaUrl"
            return $false
        }
        Write-Host '[通过] CUDA 最小编译测试'
    }
    Write-Host '[通过] 编译环境检查完成。'
    return $true
}
