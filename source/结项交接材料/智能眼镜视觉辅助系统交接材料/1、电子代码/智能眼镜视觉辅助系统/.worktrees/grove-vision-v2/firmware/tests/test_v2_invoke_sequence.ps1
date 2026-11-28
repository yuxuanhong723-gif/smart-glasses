$ErrorActionPreference = 'Stop'

$source = Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\main\vision_ai_v2_service.cpp') -Raw

if ($source -notmatch 'kMaxInvokeFrames\s*=\s*2') {
    throw 'INVOKE must reserve one frame for the command response and one for the inference event.'
}
if ($source -notmatch 'is_v2_invoke_event') {
    throw 'INVOKE polling must skip the response and accept only the V2 inference event.'
}
if ($source -notmatch 'for \(int frame = 0; frame < kMaxInvokeFrames') {
    throw 'INVOKE polling must consume both SSCMA frames in order.'
}

Write-Host 'PASS: V2 INVOKE response/event sequence is handled.'
