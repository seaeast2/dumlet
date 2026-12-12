# Test-only experiment. Run after an x64 Debug build in an x64 VS developer shell.
[CmdletBinding()]
param([string] $RapidJsonIncludeDir, [switch] $RetainFirst)

$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..\..\..')
try {
    $out = if ($RetainFirst) { 'test\tmp\arc-retain' } else { 'test\tmp\arc-poc' }
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    $parser = Get-Content -LiteralPath 'dumlet\frontend\ParseExpr.cpp' -Encoding UTF8 -Raw
    $old = 'return ParseExpressionImpl(false);'
    if ([regex]::Matches($parser, [regex]::Escape($old)).Count -ne 1) {
        throw 'Unexpected parser version. Review the assignment restriction first.'
    }
    $parser.Replace($old, 'return ParseExpressionImpl(true);') |
        Set-Content -LiteralPath "$out\ParseExpr.cpp" -Encoding UTF8
    $objects = Get-ChildItem -Path 'dumlet\x64Debug\*.obj' |
        Where-Object { $_.Name -ne 'ParseExpr.obj' } |
        Select-Object -ExpandProperty FullName
    if (-not $objects) { throw 'Build x64 Debug before running this experiment.' }
    $includes = @('/I', 'dumlet', '/I', 'dumlet\frontend')
    if ($RapidJsonIncludeDir) { $includes += @('/I', $RapidJsonIncludeDir) }
    if ($RetainFirst) {
        # Experiment only on a copy. Keep the old binding alive throughout
        # RHS evaluation, then retain, replace and finally release.
        $lowerer = Get-Content -LiteralPath 'dumlet\backend\lowering\AstLowerer.cpp' -Encoding UTF8 -Raw
        $early = 'if (arc) b.call(program.decref, {read(target)});'
        $store = 'write(target, rhs);'
        foreach ($anchor in @($early, $store)) {
            if ([regex]::Matches($lowerer, [regex]::Escape($anchor)).Count -ne 1) {
                throw "Unexpected assignment lowering. Review $anchor"
            }
        }
        $replacement = @'
auto previous = arc ? read(target) : ValueId{};
        write(target, rhs);
        if (arc) b.call(program.decref, {previous});
'@
        $lowerer.Replace($early, '').Replace($store, $replacement) |
            Set-Content -LiteralPath "$out\AstLowerer.cpp" -Encoding UTF8
        $objects = $objects | Where-Object { (Split-Path $_ -Leaf) -ne 'AstLowerer.obj' }
        & cl.exe /nologo /c /std:c++17 /EHsc /permissive- /MDd /Od /D_DEBUG @includes `
            /I dumlet\backend\lowering /Fo"$out\AstLowerer.obj" "$out\AstLowerer.cpp"
        if ($LASTEXITCODE) { throw "Lowering build failed ($LASTEXITCODE)" }
        $objects += "$out\AstLowerer.obj"
    }
    & cl.exe /nologo /std:c++17 /EHsc /permissive- /MDd /Od /D_DEBUG @includes `
        /Fo"$out\ParseExpr.obj" /Fe"$out\candidate.exe" "$out\ParseExpr.cpp" @objects
    if ($LASTEXITCODE) { throw "Candidate build failed ($LASTEXITCODE)" }
    Get-Item "$out\candidate.exe"
}
finally {
    Pop-Location
}
