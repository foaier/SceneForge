param(
    [Parameter(Mandatory=$true)][int]$TargetProcessId,
    [Parameter(Mandatory=$true)][string]$NamesPath
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
$requestedNames = Get-Content -LiteralPath $NamesPath -Raw -Encoding UTF8 | ConvertFrom-Json
if ($TargetProcessId -le 0 -or $requestedNames.Count -eq 0) { throw 'Invalid accessibility query.' }

# 只遍历指定测试进程的窗口；不发送按键，不修改用户应用。
$processCondition = [System.Windows.Automation.PropertyCondition]::new(
    [System.Windows.Automation.AutomationElement]::ProcessIdProperty, $TargetProcessId)
$windows = [System.Windows.Automation.AutomationElement]::RootElement.FindAll(
    [System.Windows.Automation.TreeScope]::Children, $processCondition)
$observations = @()
foreach ($requestedName in $requestedNames) {
    if ($requestedName -is [string]) {
        # 兼容仅按名称查询的旧用例。
        $queryName = [string]$requestedName
        $requestedRole = ''
    } else {
        $queryName = [string]$requestedName.name
        $requestedRole = [string]$requestedName.role
    }
    if ($queryName.Length -gt 0) {
        $nameCondition = [System.Windows.Automation.PropertyCondition]::new(
            [System.Windows.Automation.AutomationElement]::NameProperty, $queryName)
    } else {
        $nameCondition = [System.Windows.Automation.Condition]::TrueCondition
    }
    $element = $null
    foreach ($window in $windows) {
        $candidates = $window.FindAll([System.Windows.Automation.TreeScope]::Descendants, $nameCondition)
        foreach ($candidate in $candidates) {
            $roleMatches = $requestedRole.Length -eq 0 -or $candidate.Current.ControlType.ProgrammaticName -eq $requestedRole
            $passwordMatches = $true
            if ($requestedName -isnot [string] -and $null -ne $requestedName.PSObject.Properties['password']) {
                $passwordMatches = $candidate.Current.IsPassword -eq [bool]$requestedName.password
            }
            if ($roleMatches -and $passwordMatches) {
                $element = $candidate
                break
            }
        }
        if ($null -ne $element) { break }
    }
    if ($null -eq $element) {
        throw "Accessible element not found for name '$queryName', role '$requestedRole'"
    }

    $waitForFocus = ($requestedName -isnot [string]) -and ($null -ne $requestedName.PSObject.Properties['waitForFocus']) -and [bool]$requestedName.waitForFocus
    if ($waitForFocus) {
        # UIA 焦点传播可能落后于 Qt 的 activeFocus 信号；在独立进程中等待系统属性收敛。
        $focusDeadline = [DateTime]::UtcNow.AddSeconds(2)
        do {
            $current = $element.Current
            if ($current.HasKeyboardFocus) { break }
            Start-Sleep -Milliseconds 50
        } while ([DateTime]::UtcNow -lt $focusDeadline)
    }

    $current = $element.Current
    $focusOwnerName = ''
    $focusOwnerRole = ''
    $focusOwnerProcessId = 0
    try {
        $focusOwner = [System.Windows.Automation.AutomationElement]::FocusedElement
        if ($null -ne $focusOwner) {
            $focusOwnerCurrent = $focusOwner.Current
            $focusOwnerName = $focusOwnerCurrent.Name
            $focusOwnerRole = $focusOwnerCurrent.ControlType.ProgrammaticName
            $focusOwnerProcessId = $focusOwnerCurrent.ProcessId
        }
    } catch { }
    $observation = [ordered]@{
        name = $current.Name
        role = $current.ControlType.ProgrammaticName
        enabled = $current.IsEnabled
        focusable = $current.IsKeyboardFocusable
        focused = $current.HasKeyboardFocus
        offscreen = $current.IsOffscreen
        password = $current.IsPassword
        labelledBy = if ($null -ne $current.LabeledBy) { $current.LabeledBy.Current.Name } else { '' }
        focusOwnerName = $focusOwnerName
        focusOwnerRole = $focusOwnerRole
        focusOwnerProcessId = $focusOwnerProcessId
    }
    $togglePattern = $null
    $hasTogglePattern = $element.TryGetCurrentPattern(
        [System.Windows.Automation.TogglePattern]::Pattern, [ref]$togglePattern)
    $observation.checkable = $hasTogglePattern
    $observation.checked = $hasTogglePattern -and
        $togglePattern.Current.ToggleState -eq [System.Windows.Automation.ToggleState]::On
    $valuePattern = $null
    if (-not $current.IsPassword -and $element.TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern, [ref]$valuePattern)) {
        $observation.readOnly = $valuePattern.Current.IsReadOnly
        $observation.value = $valuePattern.Current.Value
    }
    $observations += $observation
}
ConvertTo-Json -InputObject $observations -Depth 5 -Compress
