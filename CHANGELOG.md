# Changelog

Formato baseado em [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/); versões seguem [SemVer](https://semver.org/lang/pt-BR/).
Cada versão lista os testes recomendados em [docs/TESTING.md](docs/TESTING.md).

## [0.1.0] - 2026-12-18

Primeira build: fase 1, túnel transparente.

### Adicionado
- `psmsex-gateway`: escuta TCP+UDP (padrão `0.0.0.0:9513`), autentica o cliente por token, abre uma conexão própria com o PSMoveServiceEx para cada aplicativo remoto e repassa TCP e UDP sem modificar.
- `psmsex-client`: escuta em `127.0.0.1:9512` (TCP+UDP) no lugar do PSMoveServiceEx e encaminha cada aplicativo local para o gateway.
- Roteamento de UDP por `connection_id`: cada aplicativo recebe só os próprios pacotes, mesmo com vários aplicativos e vários hosts ao mesmo tempo.
- Segurança básica: token compartilhado (comparação em tempo constante), UDP aceito só do mesmo IP da sessão TCP, limite de sessões, timeout de handshake de 5 s, limite de tamanho de quadro (16 MiB) e de fila de escrita (8 MiB).
- Nome de grupo enviado pelo cliente e registrado no log do gateway (sem filtragem ainda).
- `psmsex-probe`: ferramenta de diagnóstico que faz o handshake TCP e UDP como um cliente real e lista versão, controles, câmeras e HMDs.
- Configuração por arquivo `.ini` (`--config`) ou linha de comando; exemplos em `config/`.
- Scripts Windows: `build.ps1`, `start-gateway.bat`, `start-client.bat`, `probe.bat`, `firewall-gateway.ps1`. Script Linux: `build.sh`.
- Testes automáticos: decodificação protobuf, montagem de quadros, protocolo do link, opções de linha de comando e teste ponta a ponta (3 aplicativos → cliente → gateway → PSMS falso, token errado, PSMS desligado).
- CI no GitHub Actions (Windows x64 e Linux) que gera o pacote zip do Windows.
- Guias: README, GUIA-DE-USO, BUILD, TESTING, PROTOCOL, ROADMAP.

### Limitações conhecidas
- Grupos ainda não filtram dispositivos: todo cliente vê todos os controles, câmeras e HMDs do host A.
- Token trafega sem criptografia; use apenas em rede local confiável.
- Recursos do VDM que dependem de pipes nomeados ou memória compartilhada (câmeras virtuais por webcam, "Remote Devices", attachments, vídeo das câmeras) continuam funcionando só no host A.
- Ainda não validado com o VDM real em outro PC (teste T-10 em docs/TESTING.md).
