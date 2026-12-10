# ledger-metrics.ps1 —— 台账取数单源（行数 / 断言静态点数 / 套件数）
#
# 背景（docs/agents-ledger.md §9.4 取证坑 + AGENTS「测试」节行数口径）：
#   - 控制台默认 GBK 解码无 BOM UTF-8 会吞中文尾字节的 0x0A 并两行——本脚本全部走
#     [IO.File]::ReadAllLines / ReadAllText（BOM 检测 + UTF-8 兜底），口径与台账一致；
#   - 断言静态点数（check/skip 调用点）与实跑数是两个口径（循环展开的动态计数
#     不可静态化），AGENTS 明示「静态点数须另标、不可混写」——本脚本输出静态口径；
#   - 实跑数以 ctest（tests/main.cpp 汇总行）为准，本脚本不替代。
#
# 已登记的 PS 5.1 坑（勿改回）：
#   ① Select-String 的 MatchInfo.Matches 只含每行第一个匹配——一行多格式的
#     kSuiteFloors 表（一行 1-3 条目）会少计 22 条；计数一律走 [regex]::Matches 全文。
#   ② 非递归 Get-ChildItem 的 -Include 需路径以 \* 结尾；src/ 用 -Recurse 形态
#     （两轮实测均 151，比 \* 形态稳）。
#
# 用法：仓库根执行 `powershell -File scripts\ledger-metrics.ps1`（或 pwsh）。
# runSuite 与 kSuiteFloors 计数不相等时 exit 1（新套件漏登记下界的硬闸）。

param([string]$RepoRoot = (Get-Location).Path)

$ErrorActionPreference = 'Stop'
Set-Location $RepoRoot

function Get-LineCount([string[]]$paths)
{
    $total = 0
    foreach ($p in $paths) {
        $total += [IO.File]::ReadAllLines($p).Count
    }
    $total
}

function Get-MatchCount([string]$text, [string]$pattern)
{
    ([regex]::Matches($text, $pattern)).Count
}

# ---- src/ 与 tests/ 行数（UTF-8 口径）----
$srcFiles  = Get-ChildItem (Join-Path $RepoRoot 'src') -Include *.cpp, *.h -Recurse -File |
             ForEach-Object { $_.FullName }
$testFiles = Get-ChildItem (Join-Path $RepoRoot 'tests\*') -Include *.cpp, *.h -File |
             ForEach-Object { $_.FullName }

$srcLines  = Get-LineCount $srcFiles
$testLines = Get-LineCount $testFiles

# ---- 断言静态点数（check + skip 调用点，tests/ 全量全文逐文件计数）----
$checkCalls = 0
$skipCalls  = 0
foreach ($p in $testFiles) {
    $t = [IO.File]::ReadAllText($p)
    $checkCalls += Get-MatchCount $t 'TestHarness::check\('
    $skipCalls  += Get-MatchCount $t 'TestHarness::skip\('
}

# ---- 套件数（runSuite 注册数 vs kSuiteFloors 表条目数，两处必须相等）----
$mainText    = [IO.File]::ReadAllText((Join-Path $RepoRoot 'tests\main.cpp'))
$runSuites   = Get-MatchCount $mainText 'failed \+= runSuite\('
$floorCount  = Get-MatchCount $mainText '\{"[a-z_0-9]+", \d+\}'

# ---- 输出 ----
Write-Output ('src_files={0}' -f $srcFiles.Count)
Write-Output ('src_lines={0}' -f $srcLines)
Write-Output ('test_files={0}' -f $testFiles.Count)
Write-Output ('test_lines={0}' -f $testLines)
Write-Output ('assert_static_points={0}' -f $checkCalls)
Write-Output ('skip_static_points={0}' -f $skipCalls)
Write-Output ('run_suite_registrations={0}' -f $runSuites)
Write-Output ('suite_floor_entries={0}' -f $floorCount)
if ($runSuites -ne $floorCount) {
    Write-Output ('MISMATCH: runSuite({0}) != kSuiteFloors({1}) -- missing floor entry' -f $runSuites, $floorCount)
    exit 1
}
