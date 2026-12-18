# PSMoveServiceExGateway

Compartilha um único [PSMoveServiceEx](https://github.com/Timocop/PSMoveServiceEx) (câmeras + PS Move + IMU) com vários PCs da rede, sem alterar o PSMoveServiceEx, o Virtual Device Manager (VDM), o driver do SteamVR nem o iVRy.

*Shares one PSMoveServiceEx instance with several PCs on the LAN, without modifying PSMS, VDM, the SteamVR driver or other PSMS clients.*

```
 Host A (câmeras)                              Host B / Host C (VR)
 ┌──────────────────────────┐                  ┌──────────────────────────────┐
 │ PSMoveServiceEx :9512    │                  │ VDM / iVRy / outros clientes │
 │        ▲                 │                  │        │ 127.0.0.1:9512      │
 │        │ TCP+UDP local   │   rede (LAN)     │        ▼                     │
 │ psmsex-gateway :9513  ◄──┼──────────────────┼── psmsex-client              │
 └──────────────────────────┘   TCP+UDP 9513   └──────────────────────────────┘
```

- **psmsex-gateway** roda no host A, ao lado do PSMoveServiceEx, e aceita conexões dos clientes (com senha).
- **psmsex-client** roda em cada host de VR e se passa pelo PSMoveServiceEx em `127.0.0.1:9512`. Os aplicativos continuam achando que o serviço é local.
- **psmsex-probe** testa qualquer ponta (o PSMS real ou um psmsex-client) e mostra versão, controles, câmeras e HMDs.

## Estado atual (0.1.0, fase 1)

Túnel transparente: TCP e UDP do protocolo do PSMoveServiceEx passam sem modificação, com uma sessão por aplicativo. O nome do **grupo** já é enviado e registrado, mas **ainda não filtra** dispositivos; isso vem na fase 2 (veja [docs/ROADMAP.md](docs/ROADMAP.md)).

## Começo rápido (Windows)

1. Baixe o pacote `PSMoveServiceExGateway-<versão>-win64` (artefato do GitHub Actions) ou compile com [docs/BUILD.md](docs/BUILD.md).
2. **Host A**: edite `config\gateway.ini` (troque o `token`), rode `firewall-gateway.ps1` como Administrador uma vez e abra `start-gateway.bat`.
3. **Hosts B/C**: edite `config\client.ini` (IP do host A e o mesmo `token`), feche o PSMoveService local e abra `start-client.bat`.
4. Em B/C, rode `probe.bat`: deve terminar em `RESULT: OK` com a lista de controles do host A.
5. Abra o VDM/SteamVR normalmente em B/C.

O passo a passo completo, com solução de problemas, está em **[docs/GUIA-DE-USO.md](docs/GUIA-DE-USO.md)**.

## Documentação

| Documento | Conteúdo |
| --- | --- |
| [docs/GUIA-DE-USO.md](docs/GUIA-DE-USO.md) | Instalação, configuração dos hosts, uso diário, problemas comuns |
| [docs/BUILD.md](docs/BUILD.md) | Como compilar (Windows e Linux) com CMake + vcpkg |
| [docs/TESTING.md](docs/TESTING.md) | Testes recomendados para validar cada build |
| [docs/PROTOCOL.md](docs/PROTOCOL.md) | Protocolo entre cliente e gateway |
| [docs/ROADMAP.md](docs/ROADMAP.md) | Fases planejadas |
| [CHANGELOG.md](CHANGELOG.md) | O que mudou em cada versão |

## Licença

MIT, veja [LICENSE](LICENSE).
