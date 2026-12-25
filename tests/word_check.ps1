# Uses Microsoft Word (if installed) to open the files AccessWord saved in the self-test
# and report what Word finds in them. Opens read-only; never saves.
#   word_check.ps1 <folder>
param([string]$Dir)

function Out-Line($s) { Write-Output $s }

try { $word = New-Object -ComObject Word.Application } catch { Out-Line "Word: not installed, skipped"; exit 0 }
$word.Visible = $false
$word.DisplayAlerts = 0
try {
        foreach ($name in 'word_sample.docx', 'test_new.docx', 'word_sample_saved.docx') {
            $path = Join-Path $Dir $name
            if (-not (Test-Path $path)) { continue }
            try {
                $doc = $word.Documents.Open($path, $false, $true)
                $charts = 0
                foreach ($s in $doc.InlineShapes) { if ($s.HasChart) { $charts++ } }
                $pages = $doc.ComputeStatistics(2)
                Out-Line ("Word opened {0}: pages {1}, footnotes {2}, endnotes {3}, charts {4}, tables {5}" -f $name, $pages, $doc.Footnotes.Count, $doc.Endnotes.Count, $charts, $doc.Tables.Count)
                foreach ($f in $doc.Footnotes) { Out-Line ("  footnote: " + $f.Range.Text) }
                $doc.Close(0)
            } catch { Out-Line "Word FAILED to open ${name}: $($_.Exception.Message)" }
        }
} finally {
    $word.Quit()
}

