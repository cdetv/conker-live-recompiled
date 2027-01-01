# Get-PogoMark <exe>: how an .exe was built, from the mark the linker leaves in it (to-do 488): 'PGU' = laid out by a
# profile (what -Pgo ships), 'PGI' = the slow training build (never ships), 'LTCG' = link-time code generation only,
# '' = a plain build. Dot-source it (build_pgo.ps1, package_release.ps1).
function Get-PogoMark([string]$Exe) {
    $Stream = [IO.File]::OpenRead($Exe)
    try {
        $Pe = [Reflection.PortableExecutable.PEReader]::new($Stream)
        foreach ($Entry in $Pe.ReadDebugDirectory()) {
            if ([int]$Entry.Type -ne 13) { continue }       # IMAGE_DEBUG_TYPE_POGO
            $Bytes = [byte[]]@($Pe.GetSectionData($Entry.DataRelativeVirtualAddress).GetContent(0, 4))
            [Array]::Reverse($Bytes)
            return [Text.Encoding]::ASCII.GetString($Bytes).Trim([char]0)
        }
        return ''
    } finally { $Stream.Dispose() }
}
