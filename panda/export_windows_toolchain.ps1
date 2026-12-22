param(
  [Parameter(Mandatory=$true)][string]$PythonExe,
  [Parameter(Mandatory=$true)][string]$DepotTools,
  [Parameter(Mandatory=$true)][string]$VisualStudioRoot,
  [Parameter(Mandatory=$true)][string]$WindowsSdkRoot,
  [Parameter(Mandatory=$true)][string]$Scratch,
  [string]$DebuggersRoot
)
$ErrorActionPreference='Stop'
$packager=Join-Path $Scratch 'packager'
$sdk=Join-Path $Scratch 'sdk-root'
$output=Join-Path $Scratch 'export'
foreach($directory in @($packager,$sdk,$output)){
  [IO.Directory]::CreateDirectory($directory)|Out-Null
}
foreach($name in @('package_from_installed.py','get_toolchain_if_necessary.py')){
  Copy-Item -LiteralPath (Join-Path $DepotTools ('win_toolchain\'+$name)) -Destination $packager -Force
}
if(-not (Test-Path (Join-Path $VisualStudioRoot 'VC\Tools\MSVC'))){throw 'Visual Studio C++ tools missing'}
if(-not (Test-Path (Join-Path $WindowsSdkRoot 'Include\10.0.26100.0'))){throw 'Required SDK version missing'}
# A private SDK view allows ARM Windows to supply separately extracted x64
# debuggers, without changing the installed SDK or its registry entries.
foreach($item in (Get-ChildItem -LiteralPath $WindowsSdkRoot)){
  if($item.Name -eq 'Debuggers' -and $DebuggersRoot){continue}
  $target=Join-Path $sdk $item.Name
  if(Test-Path $target){continue}
  if($item.PSIsContainer){
    New-Item -ItemType Junction -Path $target -Target $item.FullName|Out-Null
  }else{Copy-Item -LiteralPath $item.FullName -Destination $target}
}
if($DebuggersRoot -and -not (Test-Path (Join-Path $sdk 'Debuggers'))){
  New-Item -ItemType Junction -Path (Join-Path $sdk 'Debuggers') -Target $DebuggersRoot|Out-Null
}
if(-not (Test-Path (Join-Path $sdk 'Debuggers\x64\dbghelp.dll'))){throw 'x64 SDK debugging tools missing'}
$runner=Join-Path $Scratch 'export-toolchain.py'
$code=@'
import os,pathlib,sys
packager,vs,sdk,output=map(pathlib.Path,sys.argv[1:])
sys.path.insert(0,str(packager))
import package_from_installed as upstream
# The upstream path detector excludes the Build Tools edition. Select the
# explicitly supplied installation instead; preserve its packaging/hash code.
upstream.GetVSPath=lambda:str(vs)
original=upstream.subprocess.check_output
def readInstallation(command,*args,**kwargs):
    if isinstance(command,str) and command.startswith('reg query') and 'KitsRoot10' in command:
        return '    KitsRoot10    REG_SZ    '+str(sdk)+'\\\n'
    return original(command,*args,**kwargs)
upstream.subprocess.check_output=readInstallation
os.chdir(output)
sys.argv=['package_from_installed.py','2026','-w','10.0.26100.0','--noarm']
raise SystemExit(upstream.main())
'@
[IO.File]::WriteAllText($runner,$code,[Text.UTF8Encoding]::new($false))
& $PythonExe $runner $packager $VisualStudioRoot $sdk $output
if($LASTEXITCODE -ne 0){throw 'Upstream SDK packaging failed'}
$archive=@(Get-ChildItem -LiteralPath $output -Filter '*.zip'|Where-Object {$_.Name -match '^[0-9a-f]{10}\.zip$'})
if($archive.Count -ne 1){throw 'Expected exactly one upstream-hashed toolchain archive'}
[pscustomobject]@{FileName=$archive[0].Name;SizeBytes=$archive[0].Length;Sha256=(Get-FileHash -LiteralPath $archive[0].FullName).Hash}|ConvertTo-Json -Compress
