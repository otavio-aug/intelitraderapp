# Zap Agent

Agente nativo em C++ para Android que integra dados locais do WhatsApp com o Redis. O executável monitora alterações no banco de mensagens, publica novas mensagens em uma stream e consome comandos de outra stream para cadastrar contatos no dispositivo.

Este projeto foi desenvolvido como solução para o [Desafio Técnico: Integração e Monitoramento Android Real-Time](https://github.com/intelitrader/quero-ser/blob/master/exercicios/zap.md), publicado pela [Intelitrader no repositório Quero ser Intelitrader](https://github.com/intelitrader/quero-ser). O desafio propõe sincronizar dados entre um ambiente Android restrito e uma aplicação externa, utilizando o Redis como intermediário.

> [!WARNING]
> Este projeto acessa dados privados do WhatsApp em `/data/data/com.whatsapp/` e altera os contatos do Android. Ele requer um dispositivo ou emulador com acesso **root** e deve ser utilizado somente em ambientes controlados, com autorização e em conformidade com a legislação aplicável e os termos dos serviços envolvidos.

## Sumário

- [Visão geral](#visão-geral)
- [Relação com o desafio](#relação-com-o-desafio)
- [Como funciona](#como-funciona)
- [Camada de consumo .NET](#camada-de-consumo-net)
- [Tecnologias](#tecnologias)
- [Pré-requisitos](#pré-requisitos)
- [Configuração](#configuração)
- [Compilação e execução](#compilação-e-execução)
- [Contrato das streams Redis](#contrato-das-streams-redis)
- [Estrutura do projeto](#estrutura-do-projeto)
- [Limitações e cuidados](#limitações-e-cuidados)
- [Solução de problemas](#solução-de-problemas)

## Visão geral

O Zap Agent é compilado como um **executável Android standalone**, e não como uma tela ou serviço convencional de um APK. Depois de enviado para o dispositivo por ADB, ele mantém dois fluxos em execução:

1. observa o arquivo `msgstore.db-wal` do WhatsApp com `inotify`;
2. consulta novas linhas da tabela `message` no banco `msgstore.db` e as publica no Redis;
3. escuta comandos de criação de contatos em uma Redis Stream;
4. usa o comando nativo `/system/bin/content` para inserir os contatos no Android.

Na inicialização, o maior `_id` já existente na tabela `message` é salvo em memória. Assim, somente mensagens inseridas após o início do agente são publicadas.

## Relação com o desafio

A solução está dividida entre duas branches do mesmo repositório:

| Branch | Responsabilidade no desafio |
| --- | --- |
| [`main`](https://github.com/otavio-aug/intelitraderapp/tree/main) | **Etapas 1 e 2:** ambiente Android e agente nativo que monitora o SQLite, publica mensagens no Redis e insere contatos |
| [`consumer`](https://github.com/otavio-aug/intelitraderapp/tree/consumer) | **Etapa 3:** aplicação externa em .NET que exibe as mensagens e disponibiliza a API de contatos |

Em conjunto, as branches atendem aos dois sentidos de comunicação pedidos no desafio: Android → Redis → aplicação .NET para monitoramento de mensagens e aplicação .NET → Redis → Android para cadastro de contatos.

## Como funciona

```mermaid
flowchart LR
    WA[WhatsApp] -->|atualiza msgstore.db-wal| IN[inotify]
    IN --> DB[(msgstore.db)]
    DB -->|novas mensagens| AG[Zap Agent]
    AG -->|XADD| MS[(whatsapp:messages)]
    MS -->|XREADGROUP| NET[API e worker .NET]
    NET -->|POST /contacts e XADD| CS
    CS[(contacts:commands)] -->|XREADGROUP| AG
    AG -->|comando content| CT[Contatos do Android]
    AG -->|XACK após sucesso| CS
```

### Publicação de mensagens

- O diretório `/data/data/com.whatsapp/databases/` é monitorado em busca de modificações em `msgstore.db-wal`.
- A tabela `message` é consultada por registros com `_id` maior que o último identificador processado.
- As mensagens são publicadas, em ordem crescente de `_id`, na stream `whatsapp:messages`.
- O banco é aberto em modo somente leitura.

### Cadastro de contatos

- O agente consome a stream `contacts:commands` pelo grupo `android-agent` e pelo consumidor `device-1`.
- O grupo é criado automaticamente, caso ainda não exista.
- Um comando válido precisa conter os campos `name` e `number`.
- O item recebe `XACK` somente após a inserção do contato. Em caso de falha, o agente tenta novamente a cada dois segundos.
- Comandos sem nome ou número são descartados e confirmados com `XACK`.

## Camada de consumo .NET

A branch [`consumer`](https://github.com/otavio-aug/intelitraderapp/tree/consumer) contém o `RedisQueueServer`, uma aplicação ASP.NET Core direcionada ao .NET 10. Ela completa a camada externa solicitada no desafio e utiliza o pacote `StackExchange.Redis`.

Seus dois componentes principais são:

- `RedisMessageWorker`: serviço em segundo plano que lê até dez itens por vez da stream `whatsapp:messages`, usando o grupo `dotnet-monitor` e o consumidor `dotnet-1`; imprime cada mensagem no console e executa o `XACK` após o processamento;
- `POST /contacts`: endpoint que valida `name` e `number`, cria um identificador de comando e publica os dados na stream `contacts:commands`, consumida pelo Zap Agent no Android.

### Executar a camada .NET

Com o Redis já iniciado, abra outro diretório de trabalho ou troque para a branch `consumer`:

```powershell
git switch consumer
dotnet restore
dotnet run
```

> [!IMPORTANT]
> Antes de trocar de branch, salve ou faça commit das alterações locais. A branch `consumer` possui uma estrutura própria e não contém o projeto Android desta branch.

A conexão padrão é `localhost:6379` e pode ser alterada em `appsettings.json`, na chave `Redis:ConnectionString`.

Para solicitar o cadastro de um contato, envie:

```http
POST /contacts
Content-Type: application/json

{
  "name": "Maria Silva",
  "number": "5511999999999"
}
```

Quando o pedido é válido, a API responde com HTTP `202 Accepted` e informa o `commandId`, o identificador da entrada no Redis, o nome e o número. O cadastro efetivo ocorre de forma assíncrona quando o agente Android consome o comando.

## Tecnologias

| Tecnologia | Uso no projeto |
| --- | --- |
| C++ | implementação do agente nativo |
| CMake 3.22.1 | compilação do código nativo |
| Android NDK | geração do executável para Android |
| SQLite | leitura do banco `msgstore.db` |
| hiredis | comunicação com o Redis |
| Redis Streams | transporte de mensagens e comandos |
| Gradle 9.5 | automação da compilação |
| Android Gradle Plugin 9.3.1 | configuração do módulo Android |
| ADB | envio e execução do binário no dispositivo |
| ASP.NET Core / .NET 10 | API e worker da branch `consumer` |
| StackExchange.Redis | acesso ao Redis pela aplicação .NET |

Configuração Android atual: `minSdk 24`, `targetSdk 37`, `compileSdk 37` e Java 11.

## Pré-requisitos

- Windows com PowerShell, para utilizar os scripts fornecidos;
- Android Studio com SDK e NDK instalados;
- CMake 3.22.1;
- JDK 17 ou mais recente compatível com o Gradle configurado (o código Java tem compatibilidade de origem e destino definida como Java 11);
- ADB disponível no `PATH`;
- dispositivo ou emulador Android com acesso root e uma única conexão ADB ativa;
- WhatsApp instalado, com o banco em `/data/data/com.whatsapp/databases/msgstore.db`;
- Redis disponível na máquina host, na porta `6379`;
- SDK do .NET 10, para executar a branch `consumer`;
- Git com suporte a submódulos.

> [!NOTE]
> O script de execução usa `adb root`. Em aparelhos comerciais, esse comando geralmente é bloqueado. Para desenvolvimento, prefira um emulador com imagem que permita ADB root.

## Configuração

### 1. Clonar o repositório

O `hiredis` é incluído como submódulo. Clone o projeto com:

```powershell
git clone --recurse-submodules <URL_DO_REPOSITORIO>
cd intelitraderapp
```

Caso o repositório já tenha sido clonado sem os submódulos:

```powershell
git submodule update --init --recursive
```

### 2. Iniciar o Redis

O agente se conecta a `127.0.0.1:6379`. Uma opção para iniciar o serviço no host é usar Docker:

```powershell
docker run --name zap-agent-redis --rm -p 6379:6379 redis:alpine
```

O script de execução cria o redirecionamento da porta do Android para o host com:

```powershell
adb reverse tcp:6379 tcp:6379
```

### 3. Conectar o Android

Confira se existe exatamente um dispositivo autorizado:

```powershell
adb devices
```

O status esperado é `device`. Se aparecer `unauthorized`, autorize a depuração USB no Android.

## Compilação e execução

### Execução automatizada

Na raiz do projeto, execute:

```powershell
.\scripts\autorun.ps1
```

Por padrão, o script:

1. compila a variante `Debug` para a ABI `x86`;
2. reinicia o ADB com privilégios root;
3. configura o redirecionamento da porta `6379`;
4. envia o executável para `/data/local/tmp/`;
5. adiciona permissão de execução;
6. inicia o agente e mantém os logs no terminal.

É possível informar outro tipo de build e outra ABI:

```powershell
.\scripts\autorun.ps1 -BuildType Debug -AndroidAbi x86_64
```

Use uma ABI suportada pela imagem Android conectada e configurada na compilação do NDK.

### Compilação manual

```powershell
.\gradlew.bat :app:externalNativeBuildDebug
```

O CMake grava o binário em:

```text
app/build/<BuildType>/<ABI>/zap-agent
```

Exemplo de implantação manual para `x86`:

```powershell
adb root
adb wait-for-device
adb reverse tcp:6379 tcp:6379
adb push app/build/Debug/x86/zap-agent /data/local/tmp/
adb shell chmod +x /data/local/tmp/zap-agent
adb shell /data/local/tmp/zap-agent
```

Interrompa o processo com `Ctrl+C`.

## Contrato das streams Redis

### Mensagens produzidas

| Propriedade | Valor |
| --- | --- |
| Stream | `whatsapp:messages` |
| Operação | `XADD` |
| Campos | `id`, `text`, `chatId`, `timestamp` |

Exemplo de leitura:

```text
XREAD COUNT 10 STREAMS whatsapp:messages 0
```

Exemplo de registro produzido:

```text
id        12345
text      Olá!
chatId    identificador-remoto
timestamp 1787932800000
```

O campo `timestamp` é repassado exatamente como armazenado no banco do WhatsApp.

### Comandos de contato consumidos

| Propriedade | Valor |
| --- | --- |
| Stream | `contacts:commands` |
| Grupo | `android-agent` |
| Consumidor | `device-1` |
| Campos obrigatórios | `name`, `number` |

Exemplo de criação de comando:

```text
XADD contacts:commands * name "Maria Silva" number "+5511999999999"
```

Para executar os exemplos pelo Redis CLI em um contêiner chamado `zap-agent-redis`:

```powershell
docker exec -it zap-agent-redis redis-cli
```

## Estrutura do projeto

```text
intelitraderapp/
├── app/
│   ├── build.gradle.kts              # configuração do módulo Android/NDK
│   └── src/main/
│       ├── AndroidManifest.xml        # permissões e metadados Android
│       └── cpp/
│           ├── CMakeLists.txt         # alvos nativos e dependências
│           ├── zap-agent.cpp          # ponto de entrada e monitoramento inotify
│           ├── dbmanager.*            # acesso ao banco SQLite do WhatsApp
│           ├── redisclient.*          # produção e consumo no Redis
│           ├── androidcontroller.*    # integração com contatos do Android
│           ├── definitions.h          # modelos e constantes
│           └── libs/                   # SQLite e submódulo hiredis
├── gradle/                             # wrapper e catálogo de versões
├── scripts/
│   ├── autorun.ps1                    # build, deploy e execução via ADB
│   └── format.ps1                     # formatação do código nativo
└── README.md
```

## Limitações e cuidados

- O caminho do banco, o host e a porta do Redis são constantes definidas em `definitions.h`.
- O esquema interno do WhatsApp não é uma API pública e pode mudar entre versões, quebrando a consulta à tabela `message`.
- O estado do último `_id` processado existe apenas em memória. Reiniciar o agente faz com que ele ignore todas as mensagens anteriores ao novo início.
- O consumidor Redis está fixado como `device-1`; múltiplos dispositivos exigem identificadores distintos para facilitar rastreamento e distribuição correta.
- A leitura é disparada por alterações no WAL. Uma mensagem ainda não consolidada pode aparecer somente em um evento posterior.
- Os valores recebidos do Redis têm validação mínima. Não exponha a instância Redis a origens não confiáveis.
- O executável depende de privilégios elevados para acessar dados privados de outro aplicativo.
- Apesar das permissões declaradas no manifesto, o fluxo atual executa um binário standalone e depende das permissões do usuário ADB/root que inicia o processo.

> [!IMPORTANT]
> Evitamos copiar ou abrir `msgstore.db` enquanto o WhatsApp estiver gravando dados. Como o SQLite utiliza WAL, uma cópia sem os arquivos auxiliares pode ficar incompleta ou inconsistente. Para uma análise offline, pare o aplicativo e copie o banco junto com os arquivos `-wal` e `-shm`, quando existirem.

## Solução de problemas

### `adbd cannot run as root in production builds`

A imagem Android não permite `adb root`. Utilize uma imagem de desenvolvimento/emulador compatível ou outro ambiente autorizado com root. No ambiente de desenvolvimento foi utilizado uma imagem Pixel 4.

### Falha ao abrir `msgstore.db`

Verifique se o WhatsApp está instalado, se o caminho do banco ainda corresponde ao definido em `definitions.h` e se o processo possui permissão para acessar `/data/data/com.whatsapp/`.

### Falha de conexão com o Redis

Confirme que o Redis está ativo na porta `6379` e recrie o redirecionamento:

```powershell
adb reverse --remove tcp:6379
adb reverse tcp:6379 tcp:6379
```

### Nenhum binário encontrado pelo script

Confirme a ABI do dispositivo:

```powershell
adb shell getprop ro.product.cpu.abi
```

Depois, compile e execute o script informando uma ABI compatível.

### As mensagens não aparecem imediatamente

O agente consulta o banco após alterações em `msgstore.db-wal`. Se a transação ainda não estiver visível no banco principal, a mensagem será encontrada em uma alteração posterior. Confira também se o agente foi iniciado antes da mensagem, pois registros antigos são ignorados.

---
