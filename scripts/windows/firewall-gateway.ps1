<#
.SYNOPSIS
  Libera no Firewall do Windows a porta do psmsex-gateway (host A).

.DESCRIPTION
  Cria duas regras de entrada (TCP e UDP) para a porta do gateway, apenas nos perfis
  de rede Privado e Dominio. Precisa ser executado como Administrador.
  Use -Remove para apagar as regras.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File firewall-gateway.ps1
  powershell -ExecutionPolicy Bypass -File firewall-gateway.ps1 -Port 9513 -RemoteAddress 192.168.0.0/24
  powershell -ExecutionPolicy Bypass -File firewall-gateway.ps1 -Remove
#>
param(
    [int]$Port = 9513,
    [string]$RemoteAddress = "LocalSubnet",
    [switch]$Remove
)

$ErrorActionPreference = "Stop"
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Host "Abra o PowerShell como Administrador e rode de novo." -ForegroundColor Red
    exit 1
}

$names = @("psmsex-gateway TCP $Port", "psmsex-gateway UDP $Port")
foreach ($n in $names) {
    Get-NetFirewallRule -DisplayName $n -ErrorAction SilentlyContinue | Remove-NetFirewallRule
}
if ($Remove) {
    Write-Host "Regras removidas."
    exit 0
}

New-NetFirewallRule -DisplayName $names[0] -Direction Inbound -Protocol TCP -LocalPort $Port `
    -RemoteAddress $RemoteAddress -Profile Private,Domain -Action Allow | Out-Null
New-NetFirewallRule -DisplayName $names[1] -Direction Inbound -Protocol UDP -LocalPort $Port `
    -RemoteAddress $RemoteAddress -Profile Private,Domain -Action Allow | Out-Null

Write-Host "Porta $Port (TCP e UDP) liberada para $RemoteAddress nos perfis Privado e Dominio." -ForegroundColor Green
Write-Host "Confira se a rede Wi-Fi/cabo deste PC esta marcada como 'Privada' nas configuracoes do Windows."
