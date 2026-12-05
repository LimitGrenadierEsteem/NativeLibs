# Copyright (C) 2026 Kayla's Systems
# Stage a VERSIONINFO-only update to an unsigned first-party MinGW adapter.
param([Parameter(Mandatory=$true)][string]$InputFile,[Parameter(Mandatory=$true)][string]$OutputFile,[Parameter(Mandatory=$true)][string]$Version)
$ErrorActionPreference='Stop'
$src=(Resolve-Path -LiteralPath $InputFile).Path
$dst=[IO.Path]::GetFullPath($OutputFile)
$name=[IO.Path]::GetFileName($src)
$desc=switch($name){'NativeBink.dll'{'Sunward Native Bink Decoder Bridge'} 'BinkPcBridge.dll'{'Sunward Bink PC Compatibility Bridge'} default{throw 'Not a first-party Bink adapter'}}
if(Test-Path -LiteralPath $dst){throw 'Use a new staging file'}
if((Get-AuthenticodeSignature -LiteralPath $src).Status -ne 'NotSigned'){throw 'Source is signed or unverifiable'}
if((Get-Item -LiteralPath $src).VersionInfo.FileVersion){throw 'Already versioned'}
if($Version -notmatch '^\d+\.\d+\.\d+\.\d+$'){throw 'Four-part version required'}
$parts=$Version.Split('.');foreach($part in $parts){if([int]$part -gt 65535){throw 'Version component overflow'}}
if(-not ('SunwardResourceWriter' -as [type])){
Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.ComponentModel;
public static class SunwardResourceWriter {
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern IntPtr BeginUpdateResource(string file,bool deleteExisting);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern bool UpdateResource(IntPtr h,IntPtr type,IntPtr name,ushort lang,byte[] data,uint size);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern bool EndUpdateResource(IntPtr h,bool discard);
    public static void Set(string file,byte[] data) {
        IntPtr h=BeginUpdateResource(file,false);
        if(h==IntPtr.Zero)throw new Win32Exception(Marshal.GetLastWin32Error());
        if(!UpdateResource(h,(IntPtr)16,(IntPtr)1,0x409,data,(uint)data.Length)){
            int err=Marshal.GetLastWin32Error();EndUpdateResource(h,true);throw new Win32Exception(err);
        }
        if(!EndUpdateResource(h,false))throw new Win32Exception(Marshal.GetLastWin32Error());
    }
}
'@
}
function CodeSections([string]$file){
    $b=[IO.File]::ReadAllBytes($file);$pe=[BitConverter]::ToInt32($b,60)
    if([BitConverter]::ToUInt32($b,$pe) -ne 0x4550){throw 'Not PE'}
    $n=[BitConverter]::ToUInt16($b,$pe+6);$table=$pe+24+[BitConverter]::ToUInt16($b,$pe+20)
    $sha=[Security.Cryptography.SHA256]::Create()
    try{for($i=0;$i -lt $n;$i++){
        $p=$table+40*$i
        if(([BitConverter]::ToUInt32($b,$p+36) -band 0x20000000) -ne 0){
            $size=[Math]::Min([BitConverter]::ToUInt32($b,$p+8),[BitConverter]::ToUInt32($b,$p+16))
            $offset=[BitConverter]::ToUInt32($b,$p+20)
            $section=[Text.Encoding]::ASCII.GetString($b,$p,8).TrimEnd([char]0)
            $rva=[BitConverter]::ToUInt32($b,$p+12)
            "$section/$rva/$size/"+[BitConverter]::ToString($sha.ComputeHash($b,[int]$offset,[int]$size))
        }
    }}finally{$sha.Dispose()}
}
$work=Join-Path ([IO.Path]::GetTempPath()) ('sunward-resource-'+[Guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($work)|Out-Null
try{
    $rc=Join-Path $work 'version.rc';$res=Join-Path $work 'version.res'
    $template=Get-Content -Raw (Join-Path $PSScriptRoot 'SunwardVersion.rc.in')
    $map=@{VI_MAJOR=$parts[0];VI_MINOR=$parts[1];VI_PATCH=$parts[2];VI_BUILD=$parts[3];VI_VERSION=$Version;VI_DESCRIPTION=$desc;VI_FILENAME=$name;VI_INTERNAL=[IO.Path]::GetFileNameWithoutExtension($name)}
    foreach($key in $map.Keys){$template=$template.Replace('@'+$key+'@',$map[$key])}
    [IO.File]::WriteAllText($rc,$template,[Text.Encoding]::ASCII)
    $oldPath=$env:PATH
    try{$env:PATH='C:\msys64\mingw64\bin;'+$env:PATH;& 'C:/msys64/mingw64/bin/windres.exe' -i $rc -O res -o $res;if($LASTEXITCODE -ne 0){throw 'windres failed'}}finally{$env:PATH=$oldPath}
    $bytes=[IO.File]::ReadAllBytes($res);$p=0;$data=$null
    while($p+8 -le $bytes.Length){
        $size=[BitConverter]::ToUInt32($bytes,$p);$header=[BitConverter]::ToUInt32($bytes,$p+4)
        if($header -lt 8 -or ($p+$header+$size) -gt $bytes.Length){throw 'Invalid RES record'}
        if($size -gt 0 -and $header -ge 32 -and [BitConverter]::ToUInt16($bytes,$p+8) -eq 65535 -and [BitConverter]::ToUInt16($bytes,$p+10) -eq 16 -and [BitConverter]::ToUInt16($bytes,$p+12) -eq 65535 -and [BitConverter]::ToUInt16($bytes,$p+14) -eq 1){
            if($null -ne $data){throw 'Duplicate version resource'}
            $data=New-Object byte[] $size;[Array]::Copy($bytes,$p+$header,$data,0,$size)
        }
        $p=[int]([Math]::Ceiling(($p+$header+$size)/4.0)*4)
    }
    if($null -eq $data){throw 'VERSIONINFO missing'}
    $before=@(CodeSections $src);if(!$before.Count){throw 'No executable sections'}
    Copy-Item -LiteralPath $src -Destination $dst
    [SunwardResourceWriter]::Set($dst,$data)
    if(@(Compare-Object $before @(CodeSections $dst)).Count){throw 'Executable sections changed'}
    $v=(Get-Item -LiteralPath $dst).VersionInfo
    if($v.CompanyName -ne "Kayla's Systems" -or $v.FileVersion -ne $Version -or $v.OriginalFilename -ne $name -or $v.LegalCopyright -ne "Copyright (C) 2026 Kayla's Systems"){throw 'VERSIONINFO verification failed'}
    Write-Output ("PASS "+$name+" "+$Version+" executable sections unchanged; SHA256="+(Get-FileHash $dst).Hash)
}catch{if(Test-Path -LiteralPath $dst){Remove-Item -LiteralPath $dst -Force};throw}
finally{Remove-Item -LiteralPath $work -Recurse -Force}
