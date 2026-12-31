# Prints a saved scan as a table: one line per tested position. -Every 4 shows every 4th position of smooth settings.
param([Parameter(Mandatory)][string]$File, [int]$Every = 4, [switch]$Working)
$s = Get-Content $File -Raw | ConvertFrom-Json
"$($s.name): $($s.tests) tests, $([int]$s.seconds) s. Working setting found=$($s.workingFound) compresses=$($s.workingCompresses) isStart=$($s.workingIsStart) values=$($s.working -join ', ')"
foreach ($f in $s.failures) { "PROBLEM settings $($f.knobs -join ','): $($f.what)" }
'Readings that vary by themselves (over 0.05): ' + (($s.variation.PSObject.Properties | Where-Object { $_.Value -gt 0.05 } | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join '  ')
$runs = if ($Working -and -not $s.workingIsStart) { $s.whileWorking } else { $s.alone }
foreach ($r in $runs) {
    $k = $s.knobs[$r.knob]; "--- $($k.name) (start $($k.startText))"
    '{0,15}|{1,20}|{2,17}|{3,14}|{4,11}|{5,15}|{6,5}|{7,9}|{8,15}|{9,14}|{10,15}|{11}' -f 'position', 'gain q/m/l', 'comp mem att rel', 'thd1k m/l', 'thd100 m', 'tone 100 1k 10k', 'rough', 'hiss m/0', 'echo ms', 'reverb s', 'width bal leak', 'trem pan sweep wobble (Hz)'
    for ($i = 0; $i -lt $r.points.Count; $i += $(if ($k.isSwitch) { 1 } else { $Every })) {
        $m = $r.points[$i].m
        '{0,15}|{1,6:n1} {2,6:n1} {3,6:n1}|{4,5:n1}{5,5:n1} {6:n0} {7:n0}|{8,7:n2}{9,7:n2}|{10,11:n2}|{11,5:n1}{12,5:n1}{13,5:n1}|{14,5:n2}|{15,4:n0}/{16:n0}|{17,5:n1} {18:n0}|{19,5:n1} {20:n2}|{21:n1} {22:n1} {23:n0}|{24:n1}({25:n1}) {26:n1} {27:n1} {28:n0}' -f $k.texts[$i],
            $m.gain_q, $m.gain_m, $m.gain_l, $m.comp, $m.comp_memory, $m.comp_attack, $m.comp_release, $m.thd1k_m, $m.thd1k_l, $m.thd100_m,
            $m.tone_m_04, $m.tone_m_14, $m.tone_m_24, $m.rough_l, $m.hiss_m, $m.hiss_silence, $m.echo_m, $m.echo_ms_m, $m.reverb_m, $m.reverb_s_m,
            $m.width_m, $m.balance_m, $m.leak_m, $m.trem_m, $m.trem_hz_m, $m.pan_m, $m.sweep_m, $m.wobble_m
    }
}
