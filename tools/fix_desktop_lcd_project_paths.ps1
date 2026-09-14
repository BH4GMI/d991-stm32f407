$ErrorActionPreference = 'Stop'
$dest = Join-Path ([Environment]::GetFolderPath('Desktop')) 'D991_LCD_TEST'
$projectPath = Join-Path $dest 'D991_LCD_TEST.uvprojx'
[xml]$project = Get-Content -LiteralPath $projectPath -Raw -Encoding UTF8
$common = $project.SelectSingleNode('/Project/Targets/Target/TargetOption/TargetArmAds/Cads/VariousControls/IncludePath')
$common.InnerText = '.\Core\Inc;.\Drivers\CMSIS\Core\Include;.\Drivers\CMSIS\Device\ST\STM32F4xx\Include;.\Drivers\STM32F4xx_HAL_Driver\Inc;.\driver'
$settings = New-Object System.Xml.XmlWriterSettings
$settings.Indent = $true
$settings.Encoding = New-Object System.Text.UTF8Encoding($false)
$writer = [System.Xml.XmlWriter]::Create($projectPath, $settings)
$project.Save($writer)
$writer.Dispose()

$optionsPath = Join-Path $dest 'D991_LCD_TEST.uvoptx'
if (Test-Path -LiteralPath $optionsPath) {
  [xml]$options = Get-Content -LiteralPath $optionsPath -Raw -Encoding UTF8
  foreach ($pathNode in @($options.SelectNodes('//PathWithFileName'))) {
    if ($pathNode.InnerText -like '..\driver\*') {
      $pathNode.InnerText = '.\driver\' + $pathNode.InnerText.Substring(10)
    }
  }
  $writer = [System.Xml.XmlWriter]::Create($optionsPath, $settings)
  $options.Save($writer)
  $writer.Dispose()
}
Write-Output "Fixed standalone project paths in $dest"
