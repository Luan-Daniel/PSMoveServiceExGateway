# Como compilar

O projeto é C11, compilado com CMake e com dependências do [vcpkg](https://vcpkg.io) (hoje só [libuv](https://libuv.org)).

## Windows (recomendado)

Pré-requisitos:

- [Git para Windows](https://git-scm.com/download/win)
- [Build Tools for Visual Studio 2022](https://visualstudio.microsoft.com/pt-br/downloads/) com a carga **Desenvolvimento para desktop com C++** (o Visual Studio 2022 Community completo também serve)
- [CMake 3.21+](https://cmake.org/download/) (o que vem com o Visual Studio serve se você usar o *Developer PowerShell for VS 2022*)

Passos:

```powershell
git clone https://github.com/Luan-Daniel/PSMoveServiceExGateway.git
cd PSMoveServiceExGateway
powershell -ExecutionPolicy Bypass -File scripts\windows\build.ps1
```

O script baixa o vcpkg em `.vcpkg\` na primeira vez (se `VCPKG_ROOT` não estiver definido), compila em `build\windows-x64`, roda os testes e cria `dist\PSMoveServiceExGateway-<versão>-win64.zip`. Use `-SkipTests` para pular os testes e `-Clean` para recompilar do zero.

Os executáveis são estáticos (CRT e libuv embutidos): não precisam de DLLs nem do Visual C++ Redistributable.

### Manualmente

```powershell
$env:VCPKG_ROOT = "C:\caminho\para\vcpkg"
cmake --preset windows-x64
cmake --build --preset windows-x64
ctest --preset windows-x64
cmake --install build\windows-x64 --config Release --prefix dist\pacote
```

## Linux (desenvolvimento)

```bash
sudo apt install build-essential cmake ninja-build git curl zip unzip tar pkg-config
scripts/linux/build.sh
```

Sem vcpkg, com libuv do sistema (`libuv1-dev`):

```bash
cmake -S . -B build/local -G Ninja
cmake --build build/local && ctest --test-dir build/local
```

## Estrutura do código

| Pasta | Conteúdo |
| --- | --- |
| `src/common` | Leitura de protobuf, montagem de quadros, protocolo do link, rede, log, opções |
| `src/gateway` | Motor do gateway (`psgw_gateway.c`) e `main.c` |
| `src/client` | Motor do cliente (`psgw_client.c`) e `main.c` |
| `src/probe` | Ferramenta de diagnóstico |
| `tests` | Testes unitários e ponta a ponta (rodam com `ctest`) |
| `config`, `scripts` | Exemplos de configuração e scripts de uso/compilação |

Os motores rodam num `uv_loop_t` recebido de fora, por isso o teste ponta a ponta sobe gateway, cliente, PSMS falso e aplicativos falsos no mesmo processo.

## Versão

A versão fica em `project(... VERSION x.y.z)` no `CMakeLists.txt` e em `vcpkg.json`. Ao lançar uma build nova, atualize as duas, o `CHANGELOG.md` e o `docs/TESTING.md`.
