$ErrorActionPreference = 'Stop'
$sourcePath = Join-Path $PSScriptRoot '..\keil_project\D991_F407.uvprojx'
$outputPath = Join-Path $PSScriptRoot '..\keil_project\D991_LCD_TEST.uvprojx'
$sourcePath = [IO.Path]::GetFullPath($sourcePath)
$outputPath = [IO.Path]::GetFullPath($outputPath)
[xml]$source = Get-Content -LiteralPath $sourcePath -Raw -Encoding UTF8
$target = $source.SelectSingleNode('/Project/Targets/Target[TargetName="D991_F407"]')
if ($null -eq $target) { throw 'D991_F407 target was not found in the source project.' }
$target.TargetName = 'D991_LCD_TEST'
$target.TargetOption.TargetCommonOption.OutputDirectory = '.\Objects_LCD_TEST\'
$target.TargetOption.TargetCommonOption.ListingPath = '.\Listings_LCD_TEST\'
$target.TargetOption.TargetCommonOption.OutputName = 'D991_LCD_TEST'
$target.TargetOption.TargetCommonOption.PackID = 'Keil.STM32F4xx_DFP.3.1.1'
$target.TargetOption.TargetCommonOption.SelectedForBatchBuild = '0'
$keep = @('main_lcd_test.c','stm32f4xx_it_lcd_test.c','stm32f4xx_hal_msp.c','d991_lcd.c','d991_lcd_stm32f407_hal.c','startup_stm32f407xx.s','system_stm32f4xx.c','stm32f4xx_hal.c','stm32f4xx_hal_cortex.c','stm32f4xx_hal_flash.c','stm32f4xx_hal_flash_ex.c','stm32f4xx_hal_gpio.c','stm32f4xx_hal_pwr.c','stm32f4xx_hal_pwr_ex.c','stm32f4xx_hal_rcc.c','stm32f4xx_hal_rcc_ex.c')
foreach ($group in @($target.Groups.Group)) {
  foreach ($file in @($group.Files.File)) { if ($keep -notcontains [string]$file.FileName) { $group.Files.RemoveChild($file) | Out-Null } }
  if (-not $group.Files.HasChildNodes) { $target.Groups.RemoveChild($group) | Out-Null }
}
$appGroup = $target.OwnerDocument.CreateElement('Group')
$appName = $target.OwnerDocument.CreateElement('GroupName'); $appName.InnerText = 'LCD Test Application'; $appGroup.AppendChild($appName) | Out-Null
$appFiles = $target.OwnerDocument.CreateElement('Files'); $appGroup.AppendChild($appFiles) | Out-Null
foreach ($entry in @(@{Name='main_lcd_test.c';Path='.\Core\Src\main_lcd_test.c'},@{Name='stm32f4xx_it_lcd_test.c';Path='.\Core\Src\stm32f4xx_it_lcd_test.c'})) {
  $file = $target.OwnerDocument.CreateElement('File')
  foreach ($field in @(@{N='FileName';V=$entry.Name},@{N='FileType';V='1'},@{N='FilePath';V=$entry.Path})) { $node=$target.OwnerDocument.CreateElement($field.N); $node.InnerText=$field.V; $file.AppendChild($node) | Out-Null }
  $appFiles.AppendChild($file) | Out-Null
}
$target.Groups.AppendChild($appGroup) | Out-Null

$project = New-Object System.Xml.XmlDocument
$declaration = $project.CreateXmlDeclaration('1.0', 'UTF-8', 'no')
$project.AppendChild($declaration) | Out-Null
$root = $project.CreateElement('Project')
$root.SetAttribute('xmlns:xsi', 'http://www.w3.org/2001/XMLSchema-instance')
$root.SetAttribute('xsi:noNamespaceSchemaLocation', 'project_projx.xsd')
$project.AppendChild($root) | Out-Null
$schema = $project.CreateElement('SchemaVersion')
$schema.InnerText = '2.1'
$root.AppendChild($schema) | Out-Null
$header = $project.CreateElement('Header')
$header.InnerText = '### uVision Project, (C) Keil Software'
$root.AppendChild($header) | Out-Null
$targets = $project.CreateElement('Targets')
$root.AppendChild($targets) | Out-Null
$imported = $project.ImportNode($target, $true)
$imported.TargetName = 'D991_LCD_TEST'
$imported.TargetOption.TargetCommonOption.OutputDirectory = '.\Objects_LCD_TEST\'
$imported.TargetOption.TargetCommonOption.ListingPath = '.\Listings_LCD_TEST\'
$imported.TargetOption.TargetCommonOption.OutputName = 'D991_LCD_TEST'
$targets.AppendChild($imported) | Out-Null
$rte = $project.CreateElement('RTE')
$rte.AppendChild($project.CreateElement('apis')) | Out-Null
$rte.AppendChild($project.CreateElement('components')) | Out-Null
$rte.AppendChild($project.CreateElement('files')) | Out-Null
$root.AppendChild($rte) | Out-Null

$settings = New-Object System.Xml.XmlWriterSettings
$settings.Indent = $true
$settings.Encoding = New-Object System.Text.UTF8Encoding($false)
$writer = [System.Xml.XmlWriter]::Create($outputPath, $settings)
$project.Save($writer)
$writer.Dispose()
Write-Output "Created $outputPath"
