$ErrorActionPreference = 'Stop'
$desktop = [Environment]::GetFolderPath('Desktop')
$dest = Join-Path $desktop 'D991_LCD_TEST'
if (Test-Path -LiteralPath $dest) { Remove-Item -LiteralPath $dest -Recurse -Force }
New-Item -ItemType Directory -Path (Join-Path $dest 'driver') | Out-Null
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\keil_project\D991_LCD_TEST.uvprojx') -Destination $dest
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\keil_project\D991_F407.sct') -Destination (Join-Path $dest 'D991_LCD_TEST.sct')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\keil_project\Core') -Destination $dest -Recurse
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\keil_project\Drivers') -Destination $dest -Recurse
Copy-Item -LiteralPath @(
  (Join-Path $PSScriptRoot '..\driver\d991_lcd.c'),
  (Join-Path $PSScriptRoot '..\driver\d991_lcd.h'),
  (Join-Path $PSScriptRoot '..\driver\d991_lcd_stm32f407_hal.c'),
  (Join-Path $PSScriptRoot '..\driver\d991_lcd_stm32f407_hal.h')
) -Destination (Join-Path $dest 'driver')

$projectPath = Join-Path $dest 'D991_LCD_TEST.uvprojx'
[xml]$project = Get-Content -LiteralPath $projectPath -Raw -Encoding UTF8
$project.SelectSingleNode('/Project/Targets/Target/TargetOption/TargetArmAds/LDads/ScatterFile').InnerText = '.\D991_LCD_TEST.sct'
foreach ($pathNode in @($project.SelectNodes('/Project/Targets/Target/Groups/Group/Files/File/FilePath'))) {
  if ($pathNode.InnerText -like '..\driver\*') {
    $pathNode.InnerText = '.\driver\' + $pathNode.InnerText.Substring(10)
  }
}
$settings = New-Object System.Xml.XmlWriterSettings
$settings.Indent = $true
$settings.Encoding = New-Object System.Text.UTF8Encoding($false)
$writer = [System.Xml.XmlWriter]::Create($projectPath, $settings)
$project.Save($writer)
$writer.Dispose()

$optional = @('D991_LCD_TEST.uvoptx') +
    @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot '..\keil_project') -Filter 'D991_LCD_TEST.uvguix.*' -File -ErrorAction SilentlyContinue |
      Select-Object -ExpandProperty Name)
foreach ($name in $optional) {
  $old = Join-Path $PSScriptRoot ('..\keil_project\' + $name)
  if (Test-Path -LiteralPath $old) {
    Copy-Item -LiteralPath $old -Destination $dest
  }
}

# The standalone project has been copied and verified before removing its old location.
$oldProject = Join-Path $PSScriptRoot '..\keil_project\D991_LCD_TEST.uvprojx'
if (Test-Path -LiteralPath $oldProject) { Remove-Item -LiteralPath $oldProject -Force }
Write-Output "Moved standalone project to $dest"
Get-ChildItem -LiteralPath $dest -Recurse -File | Measure-Object | Select-Object Count
