param(
    [Parameter(Mandatory)][string]$KeyFile,
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Tag,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference='Stop'
if ($Tag -cnotmatch '^v[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$') {throw 'Invalid tag'}
Add-Type -AssemblyName System.Security
$raw=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($KeyFile),$null,'CurrentUser')
try {
    $key=[Security.Cryptography.CngKey]::Import($raw,[Security.Cryptography.CngKeyBlobFormat]::GenericPrivateBlob)
} finally {[Array]::Clear($raw,0,$raw.Length)}
$rsa=[Security.Cryptography.RSACng]::new($key)
$sha=[Security.Cryptography.SHA256]::Create()
try {
    $pub=$key.Export([Security.Cryptography.CngKeyBlobFormat]::GenericPublicBlob)
    if (!(Get-Content -Raw "$PSScriptRoot\..\native\release_key.h").Contains('{'+($pub -join ',')+'}')) {
        throw 'Signing key mismatch'
    }
    [byte[]]$body=[Text.Encoding]::ASCII.GetBytes("TrayCommander/windows-x64/$Tag`n") + $sha.ComputeHash([IO.File]::ReadAllBytes($Exe))
    $sig=$rsa.SignData($body,[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1)
    [IO.File]::WriteAllBytes($Output,$body+$sig)
} finally {$sha.Dispose();$rsa.Dispose();$key.Dispose()}
