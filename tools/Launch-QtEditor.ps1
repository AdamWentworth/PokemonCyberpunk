[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$EditorExecutable,
    [Parameter(Mandatory = $true)][string]$Configuration,
    [Parameter(Mandatory = $true)][string]$StateDirectory,
    [string]$ProjectsDirectory
)

$ErrorActionPreference = 'Stop'
$editorArguments = @('--show-open-error', "--state-directory=$StateDirectory")
if ($ProjectsDirectory) {
    $editorArguments += "--projects-directory=$ProjectsDirectory"
}
& (Join-Path $PSScriptRoot 'Launch-Editor.ps1') -Configuration $Configuration `
    -QtEditorExecutable $EditorExecutable -QtEditorArguments $editorArguments -SkipBuild -Detached -DetachedLogDirectory $StateDirectory
