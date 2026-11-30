$acao      = New-ScheduledTaskAction -Execute "C:\Windows\FixCaptions.exe"
$gatilho   = New-ScheduledTaskTrigger -AtLogOn -User $env:USERNAME
$principal = New-ScheduledTaskPrincipal -UserId $env:USERNAME -LogonType Interactive -RunLevel Highest
$config    = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) -MultipleInstances IgnoreNew
Register-ScheduledTask -TaskName "FixCaptions" -Action $acao -Trigger $gatilho -Principal $principal -Settings $config -Force