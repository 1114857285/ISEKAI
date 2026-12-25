function Get-IsekaiProjectTemp {
    param(
        [Parameter(Mandatory)][string]$ProjectRoot,
        [Parameter(Mandatory)][ValidateSet('build','ai-native','test')][string]$Kind
    )

    $repo = Get-Item -LiteralPath $ProjectRoot -ErrorAction Stop
    if (!$repo.PSIsContainer -or [IO.Path]::GetPathRoot($repo.FullName) -ieq 'C:\') {
        throw 'Project-generated temporary files require an Isekai checkout outside C:.'
    }
    for ($ancestor = $repo; $ancestor; $ancestor = $ancestor.Parent) {
        if ($ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Project path must not redirect temporary writes: $($ancestor.FullName)"
        }
    }
    $path = $repo.FullName
    foreach ($name in @('.codex-work','temp',$Kind)) {
        $path = Join-Path $path $name
        if (!(Test-Path -LiteralPath $path)) { $null = [IO.Directory]::CreateDirectory($path) }
        $item = Get-Item -LiteralPath $path -Force -ErrorAction Stop
        if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Temporary output path must be a project directory: $path"
        }
    }
    return $path
}
