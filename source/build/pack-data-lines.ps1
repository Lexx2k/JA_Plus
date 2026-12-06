# Packs runs of single-value data lines ("db 12") of a listing file into lines of up to $PerLine
# values ("db 12,0,7,..."): NASM's time grows with the number of lines, and seg02.inc is almost all
# such lines. The bytes stay the same. A run stops at every other line (a label, dd, a directive,
# a "db" with more than one plain decimal value), so no label moves. Run by build-and-probe.ps1
# after the patches, just before NASM.
param([Parameter(Mandatory)][string[]]$Path, [int]$PerLine = 64)
$ErrorActionPreference = 'Stop'
if (-not ('JaPlus.DataLinePacker' -as [type])) {
    Add-Type -TypeDefinition @'
namespace JaPlus {
    public static class DataLinePacker {
        static bool IsSingleByte(string line) {
            if (line.Length < 4 || line.Length > 6 || !line.StartsWith("db ")) return false;
            for (int i = 3; i < line.Length; ++i) if (line[i] < '0' || line[i] > '9') return false;
            return true;
        }
        public static int Pack(string path, int perLine) {
            string[] lines = System.IO.File.ReadAllLines(path);
            var outLines = new System.Collections.Generic.List<string>(lines.Length / 8 + 16);
            var sb = new System.Text.StringBuilder();
            int count = 0;
            foreach (string line in lines) {
                if (IsSingleByte(line)) {
                    if (count == 0) sb.Append("db ").Append(line, 3, line.Length - 3);
                    else sb.Append(',').Append(line, 3, line.Length - 3);
                    if (++count == perLine) { outLines.Add(sb.ToString()); sb.Clear(); count = 0; }
                    continue;
                }
                if (count > 0) { outLines.Add(sb.ToString()); sb.Clear(); count = 0; }
                outLines.Add(line);
            }
            if (count > 0) outLines.Add(sb.ToString());
            System.IO.File.WriteAllLines(path, outLines, System.Text.Encoding.ASCII);
            return lines.Length - outLines.Count;
        }
    }
}
'@
}
foreach ($file in $Path) {
    $removed = [JaPlus.DataLinePacker]::Pack((Resolve-Path -LiteralPath $file).Path, $PerLine)
    "Packed $(Split-Path -Leaf $file): $removed fewer lines"
}
