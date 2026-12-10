# Run in an elevated PowerShell. Starts l5prgbd.exe at every logon, hidden, as administrator
# (reading the saved settings from firmware NVRAM needs that). Edit $exe and $args first.
$exe  = "C:\Program Files\l5prgbd\l5prgbd.exe"
$args = ""          # e.g. "effect=rainbow speed=2 nvram=off"; empty = use what L5pRgbSetup saved
$act  = New-ScheduledTaskAction -Execute $exe -Argument $args
$trg  = New-ScheduledTaskTrigger -AtLogOn
$set  = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit 0
Register-ScheduledTask -TaskName "l5prgbd" -Action $act -Trigger $trg -Settings $set -RunLevel Highest -Force
