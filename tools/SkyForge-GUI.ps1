# SPDX-License-Identifier: GPL-3.0-or-later
# SkyForge v2.0.0 — Zero-Install Windows Desktop GUI Launcher (WinForms, built into Windows!)
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$exePath = Join-Path $scriptDir 'SkyForge.exe'
if (-not (Test-Path -LiteralPath $exePath)) {
    $altExe = Join-Path (Split-Path -Parent $scriptDir) 'build\Release\SkyForge.exe'
    if (Test-Path -LiteralPath $altExe) {
        $exePath = $altExe
    } else {
        [System.Windows.Forms.MessageBox]::Show(
            "SkyForge.exe was not found beside SkyForge-GUI.ps1.",
            "SkyForge Error",
            [System.Windows.Forms.MessageBoxButtons]::OK,
            [System.Windows.Forms.MessageBoxIcon]::Error) | Out-Null
        exit 1
    }
}

$bgDark   = [System.Drawing.Color]::FromArgb(14, 21, 36)
$panelBg  = [System.Drawing.Color]::FromArgb(22, 33, 54)
$gold     = [System.Drawing.Color]::FromArgb(230, 184, 92)
$fgLight  = [System.Drawing.Color]::FromArgb(230, 237, 247)
$fgMuted  = [System.Drawing.Color]::FromArgb(150, 168, 196)

$form = New-Object System.Windows.Forms.Form
$form.Text = "SkyForge v2.0.0 — Skyrim Load-Order, BSA & Asset Atlas"
$form.Size = New-Object System.Drawing.Size(780, 580)
$form.StartPosition = "CenterScreen"
$form.BackColor = $bgDark
$form.ForeColor = $fgLight
$form.FormBorderStyle = "FixedDialog"
$form.MaximizeBox = $false

$title = New-Object System.Windows.Forms.Label
$title.Text = "SKYFORGE v2.0.0"
$title.Font = New-Object System.Drawing.Font("Segoe UI", 18, [System.Drawing.FontStyle]::Bold)
$title.ForeColor = $gold
$title.Location = New-Object System.Drawing.Point(20, 14)
$title.AutoSize = $true
$form.Controls.Add($title)

$subtitle = New-Object System.Windows.Forms.Label
$subtitle.Text = "100% Read-Only Modlist Auditor • Parallel TES5/BSA/VFS/DDS/NIF Engine • Optional ESL Patcher"
$subtitle.Font = New-Object System.Drawing.Font("Segoe UI", 9)
$subtitle.ForeColor = $fgMuted
$subtitle.Location = New-Object System.Drawing.Point(22, 48)
$subtitle.AutoSize = $true
$form.Controls.Add($subtitle)

function New-Label([string]$text, [int]$x, [int]$y) {
    $l = New-Object System.Windows.Forms.Label
    $l.Text = $text
    $l.Location = New-Object System.Drawing.Point($x, $y)
    $l.ForeColor = $fgLight
    $l.AutoSize = $true
    return $l
}

$form.Controls.Add((New-Label "MO2 Folder or Skyrim Data Folder:" 22 86))
$txtTarget = New-Object System.Windows.Forms.TextBox
$txtTarget.Location = New-Object System.Drawing.Point(22, 108)
$txtTarget.Size = New-Object System.Drawing.Size(630, 24)
$txtTarget.BackColor = $panelBg
$txtTarget.ForeColor = $fgLight
$form.Controls.Add($txtTarget)

$btnBrowseTarget = New-Object System.Windows.Forms.Button
$btnBrowseTarget.Text = "Browse..."
$btnBrowseTarget.Location = New-Object System.Drawing.Point(660, 106)
$btnBrowseTarget.Size = New-Object System.Drawing.Size(90, 27)
$btnBrowseTarget.BackColor = $panelBg
$btnBrowseTarget.ForeColor = $fgLight
$btnBrowseTarget.FlatStyle = "Flat"
$form.Controls.Add($btnBrowseTarget)

$form.Controls.Add((New-Label "MO2 Profile (auto-detected):" 22 144))
$cmbProfile = New-Object System.Windows.Forms.ComboBox
$cmbProfile.Location = New-Object System.Drawing.Point(22, 166)
$cmbProfile.Size = New-Object System.Drawing.Size(340, 24)
$cmbProfile.DropDownStyle = "DropDownList"
$cmbProfile.BackColor = $panelBg
$cmbProfile.ForeColor = $fgLight
$form.Controls.Add($cmbProfile)

$form.Controls.Add((New-Label "Output Folder (never writes inside your modlist):" 22 204))
$txtOut = New-Object System.Windows.Forms.TextBox
$txtOut.Text = (Join-Path $scriptDir 'SkyForge_Output')
$txtOut.Location = New-Object System.Drawing.Point(22, 226)
$txtOut.Size = New-Object System.Drawing.Size(630, 24)
$txtOut.BackColor = $panelBg
$txtOut.ForeColor = $fgLight
$form.Controls.Add($txtOut)

$btnBrowseOut = New-Object System.Windows.Forms.Button
$btnBrowseOut.Text = "Browse..."
$btnBrowseOut.Location = New-Object System.Drawing.Point(660, 224)
$btnBrowseOut.Size = New-Object System.Drawing.Size(90, 27)
$btnBrowseOut.BackColor = $panelBg
$btnBrowseOut.ForeColor = $fgLight
$btnBrowseOut.FlatStyle = "Flat"
$form.Controls.Add($btnBrowseOut)

$chkAssets = New-Object System.Windows.Forms.CheckBox
$chkAssets.Text = "Inspect DDS / NIF binary assets for Skyrim SE/AE hazards"
$chkAssets.Checked = $true
$chkAssets.Location = New-Object System.Drawing.Point(22, 266)
$chkAssets.AutoSize = $true
$form.Controls.Add($chkAssets)

$chkPatch = New-Object System.Windows.Forms.CheckBox
$chkPatch.Text = "Also generate optional SkyForge_Patch.esp in Output Folder (off = pure read-only audit)"
$chkPatch.Checked = $false
$chkPatch.Location = New-Object System.Drawing.Point(22, 290)
$chkPatch.AutoSize = $true
$form.Controls.Add($chkPatch)

$chkOpen = New-Object System.Windows.Forms.CheckBox
$chkOpen.Text = "Open interactive HTML5 Load-Order Atlas when finished"
$chkOpen.Checked = $true
$chkOpen.Location = New-Object System.Drawing.Point(22, 314)
$chkOpen.AutoSize = $true
$form.Controls.Add($chkOpen)

$btnScan = New-Object System.Windows.Forms.Button
$btnScan.Text = "Run Scan"
$btnScan.Location = New-Object System.Drawing.Point(22, 350)
$btnScan.Size = New-Object System.Drawing.Size(130, 34)
$btnScan.BackColor = $gold
$btnScan.ForeColor = $bgDark
$btnScan.Font = New-Object System.Drawing.Font("Segoe UI", 10, [System.Drawing.FontStyle]::Bold)
$btnScan.FlatStyle = "Flat"
$form.Controls.Add($btnScan)

$btnDemo = New-Object System.Windows.Forms.Button
$btnDemo.Text = "Run Demo"
$btnDemo.Location = New-Object System.Drawing.Point(162, 350)
$btnDemo.Size = New-Object System.Drawing.Size(110, 34)
$btnDemo.BackColor = $panelBg
$btnDemo.ForeColor = $fgLight
$btnDemo.FlatStyle = "Flat"
$form.Controls.Add($btnDemo)

$btnOpen = New-Object System.Windows.Forms.Button
$btnOpen.Text = "Open HTML5 Atlas"
$btnOpen.Location = New-Object System.Drawing.Point(282, 350)
$btnOpen.Size = New-Object System.Drawing.Size(150, 34)
$btnOpen.BackColor = $panelBg
$btnOpen.ForeColor = $fgLight
$btnOpen.FlatStyle = "Flat"
$btnOpen.Enabled = $false
$form.Controls.Add($btnOpen)

$logBox = New-Object System.Windows.Forms.TextBox
$logBox.Multiline = $true
$logBox.ReadOnly = $true
$logBox.ScrollBars = "Vertical"
$logBox.Font = New-Object System.Drawing.Font("Consolas", 9)
$logBox.BackColor = [System.Drawing.Color]::FromArgb(9, 14, 24)
$logBox.ForeColor = [System.Drawing.Color]::FromArgb(190, 210, 235)
$logBox.Location = New-Object System.Drawing.Point(22, 396)
$logBox.Size = New-Object System.Drawing.Size(728, 130)
$form.Controls.Add($logBox)

$script:lastReport = $null

function Refresh-Profiles {
    $cmbProfile.Items.Clear()
    $t = $txtTarget.Text.Trim()
    if (-not (Test-Path -LiteralPath (Join-Path $t 'ModOrganizer.ini'))) { return }
    $lines = & $exePath list-profiles $t
    $sel = ''
    foreach ($line in $lines) {
        if ($line -like 'SELECTED=*') { $sel = $line.Substring(9) }
        elseif ($line -like 'PROFILE=*') { [void]$cmbProfile.Items.Add($line.Substring(8)) }
    }
    if ($sel -and $cmbProfile.Items.Contains($sel)) { $cmbProfile.SelectedItem = $sel }
    elseif ($cmbProfile.Items.Count -gt 0) { $cmbProfile.SelectedIndex = 0 }
}

$btnBrowseTarget.Add_Click({
    $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
    $dlg.Description = "Select your Mod Organizer 2 folder (containing ModOrganizer.ini) or Skyrim Data folder"
    if ($dlg.ShowDialog() -eq "OK") {
        $txtTarget.Text = $dlg.SelectedPath
        Refresh-Profiles
    }
})

$btnBrowseOut.Add_Click({
    $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
    $dlg.Description = "Choose where SkyForge should save reports and optional patches"
    if ($dlg.ShowDialog() -eq "OK") {
        $txtOut.Text = $dlg.SelectedPath
    }
})

$txtTarget.Add_Leave({ Refresh-Profiles })

function Invoke-SkyForge([string[]]$cliArgs) {
    $btnScan.Enabled = $false
    $btnDemo.Enabled = $false
    $logBox.Text = "Running SkyForge...`r`n"
    $form.Refresh()
    try {
        $output = & $exePath @cliArgs 2>&1 | Out-String
        $logBox.Text = $output
        $reportPath = Join-Path $txtOut.Text.Trim() 'SkyForge_Report.html'
        if (Test-Path -LiteralPath $reportPath) {
            $script:lastReport = $reportPath
            $btnOpen.Enabled = $true
            if ($chkOpen.Checked) {
                Start-Process $reportPath
            }
        }
    } finally {
        $btnScan.Enabled = $true
        $btnDemo.Enabled = $true
    }
}

$btnScan.Add_Click({
    $target = $txtTarget.Text.Trim()
    if (-not $target -or -not (Test-Path -LiteralPath $target)) {
        [System.Windows.Forms.MessageBox]::Show("Please select a valid MO2 folder or Skyrim Data folder first.", "SkyForge") | Out-Null
        return
    }
    $cli = @('scan', $target, '--out', $txtOut.Text.Trim())
    if ($cmbProfile.SelectedItem) { $cli += @('--profile', [string]$cmbProfile.SelectedItem) }
    if (-not $chkAssets.Checked) { $cli += '--no-assets' }
    if ($chkPatch.Checked) { $cli += '--patch' }
    Invoke-SkyForge $cli
})

$btnDemo.Add_Click({
    Invoke-SkyForge @('demo', '--out', $txtOut.Text.Trim())
})

$btnOpen.Add_Click({
    if ($script:lastReport -and (Test-Path -LiteralPath $script:lastReport)) {
        Start-Process $script:lastReport
    }
})

[void]$form.ShowDialog()
