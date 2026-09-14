$ErrorActionPreference = 'Stop'
$projectPath = Join-Path $PSScriptRoot '..\keil_project\D991_F407.uvprojx'
$projectPath = [IO.Path]::GetFullPath($projectPath)
[xml]$xml = Get-Content -LiteralPath $projectPath -Raw -Encoding UTF8
$targets = $xml.Project.Targets
$source = $targets.Target | Where-Object { $_.TargetName -eq 'D991_F407' }
if ($null -eq $source) { throw 'D991_F407 target was not found.' }
$existing = @($targets.Target) | Where-Object { $_.TargetName -eq 'D991_LCD_TEST' }
if ($existing) { $targets.RemoveChild($existing) | Out-Null }
$target = $source.Clone()
$target.TargetName = 'D991_LCD_TEST'
$target.TargetOption.TargetCommonOption.OutputName = 'D991_LCD_TEST'
$target.TargetOption.TargetCommonOption.PackID = 'Keil.STM32F4xx_DFP.3.1.1'
$target.TargetOption.TargetCommonOption.SelectedForBatchBuild = '0'

$keep = @(
  'main_lcd_test.c', 'stm32f4xx_it_lcd_test.c', 'stm32f4xx_hal_msp.c',
  'd991_lcd.c', 'd991_lcd_stm32f407_hal.c',
  'startup_stm32f407xx.s', 'system_stm32f4xx.c',
  'stm32f4xx_hal.c', 'stm32f4xx_hal_cortex.c', 'stm32f4xx_hal_flash.c',
  'stm32f4xx_hal_flash_ex.c', 'stm32f4xx_hal_gpio.c', 'stm32f4xx_hal_pwr.c',
  'stm32f4xx_hal_pwr_ex.c', 'stm32f4xx_hal_rcc.c', 'stm32f4xx_hal_rcc_ex.c'
)
foreach ($group in @($target.Groups.Group)) {
  foreach ($file in @($group.Files.File)) {
    if ($keep -notcontains [string]$file.FileName) { $group.Files.RemoveChild($file) | Out-Null }
  }
  if (-not $group.Files.HasChildNodes) { $target.Groups.RemoveChild($group) | Out-Null }
}
$target.Groups.Group | ForEach-Object { $_.GroupName = 'LCD Test' }
$appGroup = $target.Groups.Group | Select-Object -First 1
if ($null -eq $appGroup) {
  $appGroup = $target.OwnerDocument.CreateElement('Group')
  $appGroup.AppendChild($target.OwnerDocument.CreateElement('GroupName')) | Out-Null
  $appGroup.AppendChild($target.OwnerDocument.CreateElement('Files')) | Out-Null
  $target.Groups.AppendChild($appGroup) | Out-Null
}
$appGroup.GroupName = 'LCD Test Application'
foreach ($entry in @(
  @{ Name = 'main_lcd_test.c'; Path = '.\Core\Src\main_lcd_test.c'; Type = '1' },
  @{ Name = 'stm32f4xx_it_lcd_test.c'; Path = '.\Core\Src\stm32f4xx_it_lcd_test.c'; Type = '1' }
)) {
  $file = $target.OwnerDocument.CreateElement('File')
  foreach ($pair in @(@{ Name = 'FileName'; Value = $entry.Name }, @{ Name = 'FileType'; Value = $entry.Type }, @{ Name = 'FilePath'; Value = $entry.Path })) {
    $node = $target.OwnerDocument.CreateElement($pair.Name)
    $node.InnerText = $pair.Value
    $file.AppendChild($node) | Out-Null
  }
  $appGroup.Files.AppendChild($file) | Out-Null
}
$targets.AppendChild($target) | Out-Null
$settings = New-Object System.Xml.XmlWriterSettings
$settings.Indent = $true
$settings.Encoding = New-Object System.Text.UTF8Encoding($false)
$settings.OmitXmlDeclaration = $false
$writer = [System.Xml.XmlWriter]::Create($projectPath, $settings)
$xml.Save($writer)
$writer.Dispose()
Write-Output "Added D991_LCD_TEST target to $projectPath"
