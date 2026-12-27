# MoveUFFv2 — Controlador Universal IEC 61850

Firmware do **Controlador Universal (UC)** do projeto **MoveUFF** (Faculdade de Engenharia Elétrica — Universidade Federal Fluminense).

O UC transforma um veículo elétrico (hoje, uma bicicleta elétrica com bateria e subsistema de hidrogênio) em um **IED** (Intelligent Electronic Device) modelado segundo a norma **IEC 61850**. Qualquer supervisório compatível com MMS, como o **Elipse E3**, consegue ler as medições e comandar os relés do veículo sem driver proprietário.

O código roda em uma **Orange Pi Zero 2W** (Allwinner H618, Linux Armbian/Debian) e é baseado na biblioteca open-source [libiec61850](https://github.com/mz-automation/libiec61850).

---

## Sumário

1. [Arquitetura](#arquitetura)
2. [Estrutura do repositório](#estrutura-do-repositório)
3. [Hardware e pinos](#hardware-e-pinos)
4. [Modelo de dados IEC 61850](#modelo-de-dados-iec-61850)
5. [Instalação passo a passo](#instalação-passo-a-passo)
6. [Como executar](#como-executar)
7. [Configuração](#configuração)
8. [Regenerar o modelo de dados](#regenerar-o-modelo-de-dados)
9. [Gêmeo digital: reports, simulação e ponte MMS](#gêmeo-digital-reports-simulação-e-ponte-mms)
10. [Pendências conhecidas](#pendências-conhecidas)
11. [Créditos e licença](#créditos-e-licença)

---

## Arquitetura

O sistema segue a pirâmide de automação da IEC 61850, em três níveis:

```
 NÍVEL DE ESTAÇÃO      Supervisório (Elipse E3 ou outro cliente MMS)
                                  │  MMS sobre TCP/IP, porta 102
                                  ▼
 NÍVEL DE VÃO          Orange Pi Zero 2W  ──  servidor MMS (este repositório)
                          ▲            ▲              │
          JSON via TCP    │            │ UART (NMEA)  │ GPIO (Active-LOW)
          127.0.0.1:2026  │            │ /dev/ttyS5   ▼
                          │            │
 NÍVEL DE PROCESSO   Instrumentação   GPS       6 relés: lanterna, motor,
                     (tensões,                  alarme, trava da bateria,
                      correntes, H2)            célula e tanque de H2
```

**Fluxo de dados no UC:**

1. **Medições elétricas e de H2:** um processo de instrumentação, que roda na mesma placa, envia as leituras em JSON por TCP. O UC atua como **cliente TCP** e se conecta em `127.0.0.1:2026`.
2. **GPS:** lido pela serial `/dev/ttyS5` a 9600 bps (sentenças NMEA).
3. **Modelo IEC 61850:** cada leitura atualiza o atributo correspondente em memória, com valor, qualidade (`q`) e estampa de tempo (`t`).
4. **Comandos:** o supervisório escreve em `Pos` (modelo de controle `DIRECT_NORMAL`), e o UC aciona o relé pela GPIO.

---

## Estrutura do repositório

```
MoveUFFv2/
├── server/
│   ├── server_unified_io/        <-- SERVIDOR ATUAL DO MoveUFF
│   │   ├── server_example_basic_io.c   Servidor MMS, threads de GPS e de sensores, controle dos relés
│   │   ├── config.h                    Pinos, portas e endereços (edite aqui)
│   │   ├── static_model.c / .h         Modelo IEC 61850 gerado a partir do .icd
│   │   ├── moveuff_v2.icd              Descrição SCL do IED (fonte do modelo)
│   │   ├── genmodel.jar                Gerador do static_model a partir do .icd
│   │   ├── teste2026.py                Injetor de JSON de teste (ver Pendências)
│   │   └── Makefile
│   ├── goose_publisher/ goose_subscriber/ mms_utility/   Exemplos da libiec61850
│   └── ...
├── legacy/                       Versões anteriores, mantidas só para consulta
│   ├── server_bike_io/  server_stg_io/  server_ctrl_io/  server_hyd_io/
│   ├── temp/
│   └── backup_server_unified.c
├── src/ hal/ config/ ...         Código da biblioteca libiec61850
└── COPYING                       Licença GPLv3
```

> As pastas em `legacy/` são as versões em que cada dispositivo lógico tinha um servidor separado. Elas foram unificadas em `server/server_unified_io`. Não use `legacy/` para novos desenvolvimentos.

---

## Hardware e pinos

| Componente | Função |
|---|---|
| Orange Pi Zero 2W | Controlador Universal (IED), servidor MMS |
| Bateria LiFePO4 36 V + BMS + fusível | Alimentação principal |
| Conversores Buck 36→5 V e 36→12 V | Alimentação da placa e dos periféricos |
| Módulo GPS | Localização, via UART `/dev/ttyS5`, 9600 bps |
| Módulos de relé eletromecânico | Atuação ON/OFF, lógica **Active-LOW** |

**Mapa de relés** (numeração wiringPi; definida em `server/server_unified_io/config.h`):

| Relé | wPi | Pino físico | Nó lógico |
|---|---|---|---|
| Lanterna | 23 | 22 | `B1EBK/LANTXSWI1` |
| Motor BLDC | 24 | 12 | `B1EBK/MOTXSWI1` |
| Alarme de segurança | 9 | 16 | `B1EBK/ALMXSWI1` |
| Trava da bateria | 10 | 18 | `B1STG/XSWI1` |
| Célula de H2 | 21 | 31 | `B1HYD/CELXSWI1` |
| Tanque de H2 | 8 | 15 | `B1HYD/TNKXSWI1` |
| Válvula de H2 | a definir | 10 | a definir |

> Active-LOW: `LOW` liga o relé e `HIGH` desliga. Na inicialização, todos os relés começam em `HIGH` (desligados).

---

## Modelo de dados IEC 61850

O IED é dividido em dispositivos lógicos:

| Dispositivo lógico | Subsistema |
|---|---|
| `B1EBK` | Bicicleta: lanterna, motor, alarme, GPS |
| `B1STG` | Armazenamento: bateria e trava |
| `B1HYD` | Hidrogênio: célula a combustível, tanque, cilindro |

**Medições publicadas** (origem → atributo):

| Origem | Atributo IEC 61850 |
|---|---|
| `Tensao_Bateria_Principal` (JSON) | `B1STG/SBAT1.ExtVol` (`instMag`, `mag`, `q`, `t`) |
| `Corrente_Bateria_Principal` (JSON) | `B1STG/DBAT1.Amp` (`instMag`, `mag`, `q`, `t`) |
| `SoC_percent` (JSON) | `B1STG/DBAT1.SocEffAhrPct` (`instMag`, `mag`, `q`, `t`) |
| `Pressao_Cilindro_Hidrogenio` (JSON) | `B1HYD/DSTK1.InH2Pres` |
| `Corrente_Celula_Hidrogenio` (JSON) | `B1HYD/DSTK1.OutDCA` |
| `Tensao_Celula_Hidrogenio` (JSON) | `B1HYD/DSTK1.OutDCV` |
| `Nivel_Cilindro_Hidrogenio` (JSON) | `B1HYD/KTNK1.LevPct` |
| GPS (NMEA) | `B1EBK/TLOC1.GeoLoc` (latitude, longitude, `q`, `t`), `NavFai`, `SatAvl` |
| GPS (NMEA, velocidade em nós → m/s) | `B1EBK/TMVM1.MvmRteSv` (`instMag`, `mag`, `q`, `t`) |
| Tensão × corrente da bateria (calculado) | `B1STG/DBAT1.Watt` (`instMag`, `mag`, `q`, `t`) |

### Por que a bateria usa DBAT/SBAT e não ZBAT

A IEC 61850-7-420 ed. 2 (2021) diz que os nós lógicos **ZBAT/ZBTC** servem para baterias **auxiliares** (alimentação de IEDs, corrente de excitação etc.) e **não são adequados** para sistemas de armazenamento de energia. Para a bateria de um recurso energético distribuído, a norma define **DBAT** (estados e medições do banco de baterias) e **SBAT** (supervisão: medições e alarmes). A bateria LiFePO4 de 36 V é a fonte de tração do veículo, então ela é armazenamento de energia, e não bateria auxiliar.

| Grandeza | Antes | Agora | Definição na 7-420 ed. 2 |
|---|---|---|---|
| Tensão da bateria | `ZBAT1.Vol` | `SBAT1.ExtVol` | External battery DC voltage |
| Corrente da bateria | `ZBAT1.Amp` | `DBAT1.Amp` | Battery drain DC current |
| Estado de carga (%) | `DBAT1.SocPro.stVal` | `DBAT1.SocEffAhrPct` | State of charge as percentage of effective capacity |

A migração também corrigiu um erro: `DBAT1.SocPro` é um **SPS (booleano)** que indica se a proteção de SoC está ativa. O SoC em porcentagem era gravado nele e, por ser de tipo diferente, **nunca era publicado** (o cliente MMS sempre lia `false`).

> **Atenção no Elipse E3:** os tags da bateria mudaram de endereço. Atualize `ZBAT1.Vol` → `SBAT1.ExtVol`, `ZBAT1.Amp` → `DBAT1.Amp` e o SoC para `DBAT1.SocEffAhrPct`.

**Comandos** (modelo de controle `CONTROL_MODEL_DIRECT_NORMAL`): `Pos` de `LANTXSWI1`, `MOTXSWI1`, `ALMXSWI1`, `XSWI1`, `CELXSWI1` e `TNKXSWI1`.

O modelo completo está em `server/server_unified_io/moveuff_v2.icd`.

---

## Instalação passo a passo

Todos os comandos abaixo são executados na Orange Pi.

**1. Atualize o sistema e instale as ferramentas**
```bash
sudo apt update -y
sudo apt install build-essential git cmake libsqlite3-dev -y
```

**2. Instale o WiringOP (GPIO da Orange Pi)**
```bash
cd ~
git clone https://github.com/orangepi-xunlong/wiringOP.git
cd wiringOP
./build
```

**3. Baixe este repositório e compile a biblioteca**
```bash
cd ~
git clone https://github.com/JoaoMagalhaes01/MoveUFFv2.git
cd MoveUFFv2
make clean && make
sudo make install
sudo ldconfig
```

**4. Compile o servidor do MoveUFF**
```bash
cd server/server_unified_io
make clean && make
```

---

## Como executar

```bash
cd ~/MoveUFFv2/server/server_unified_io
sudo ./server_example_basic_io          # porta MMS padrão (102)
sudo ./server_example_basic_io 10102    # porta MMS alternativa
```

`sudo` é necessário para acessar a GPIO e para abrir a porta 102.

Ao iniciar, o terminal mostra o mapa de relés, a porta MMS e o estado das conexões com o GPS e com a instrumentação. Depois disso, conecte o supervisório (por exemplo, o Elipse E3) ao IP da Orange Pi na porta configurada.

---

## Configuração

Tudo o que depende da placa ou da rede fica em **`server/server_unified_io/config.h`**:

| Constante | Valor atual | Uso |
|---|---|---|
| `RELAY_*_PIN` | ver tabela de pinos | Pinos wiringPi dos relés |
| `MMS_DEFAULT_PORT` | `102` | Porta do servidor MMS |
| `GPS_SERIAL_DEVICE` / `GPS_SERIAL_BAUD` | `/dev/ttyS5` / `9600` | Serial do GPS |
| `INSTRUMENTATION_HOST` / `INSTRUMENTATION_PORT` | `127.0.0.1` / `2026` | Origem do JSON de medições |
| `INSTRUMENTATION_RETRY_MS` | `2000` | Espera entre tentativas de reconexão |

Depois de alterar, recompile com `make clean && make`.

---

## Regenerar o modelo de dados

Se o arquivo `.icd` for alterado, gere de novo o `static_model.c` e o `static_model.h`:

```bash
cd server/server_unified_io
java -jar genmodel.jar moveuff_v2.icd
make clean && make
```

O gerador também está em `tools/model_generator/`.

---

## Gêmeo digital: reports, simulação e ponte MMS

Base do supervisório web em tempo real (teste piloto do gêmeo digital): a tela mostra onde a bike está, a velocidade e o consumo, com o menor atraso possível.

### O que o IED publica a mais

- **Velocidade:** lida da sentença RMC do GPS (campo 7, em nós), convertida para m/s e publicada em `TMVM1.MvmRteSv`. Pela IEC 61850-7-4, o TMVM é o sensor de movimento e o `MvmRteSv` é a velocidade em m/s.
- **Potência da bateria:** tensão × corrente, publicada em `DBAT1.Watt`.
- **Leitura do GPS mais robusta:** a divisão da sentença NMEA não usa mais `strtok`, que juntava campos vazios (`,,`) e podia deslocar os campos seguintes.

### Reports IEC 61850

Antes, o cliente tinha que perguntar os valores ao IED o tempo todo (polling). Agora o `LLN0` de `B1EBK` tem:

- **DataSet `dsGemeo`:** posição, velocidade, tensão, corrente, potência e SoC da bateria, dados da célula de H2 e o estado dos seis relés.
- **Report Control Block `urcbGemeo`** (não bufferizado, até 4 clientes: `urcbGemeo01` a `urcbGemeo04`): o IED envia um report sozinho quando um valor muda (`dchg`), quando a qualidade muda (`qchg`), a cada 1 s (`intgPd`) e quando o cliente pede uma foto completa (`gi`). O `bufTime` de 50 ms junta num só report as mudanças que chegam quase juntas.

Para isso, os atributos `latitude` e `longitude` do tipo `VSS_Generic` passaram a ter `dchg="true"`. O Elipse continua funcionando como antes; se quiser, ele também pode usar o report.

### Modo simulação (rodar sem a bike)

Compila o servidor para um PC Linux (ou WSL no Windows), sem a Orange Pi. O GPS vira um percurso gravado e os relés só aparecem no terminal.

```bash
# 1. Biblioteca (uma vez, na raiz do repositório)
make

# 2. Percurso de teste (já existe um em sim/percurso_exemplo.nmea)
cd sim
python3 gera_percurso.py            # opções: --lat --lon --vel --voltas -o arquivo.nmea

# 3. Instrumentação simulada (servidor TCP na porta 2026), num terminal
python3 instrumentacao_sim.py

# 4. Servidor IEC 61850 em modo simulação, em outro terminal
cd ../server/server_unified_io
make clean && make SIMULACAO=1
./server_example_basic_io 10102     # porta alta, sem sudo
```

Outro percurso: `MOVEUFF_PERCURSO=/caminho/arquivo.nmea ./server_example_basic_io 10102`.

Os valores da instrumentação simulada acompanham a velocidade do percurso, mas são **ilustrativos**, não um modelo calibrado da bike. As coordenadas do percurso de exemplo também são só para teste.

### Ponte MMS → JSON

`gemeo/ponte_mms` é um cliente MMS que habilita o report `urcbGemeo` e escreve uma linha JSON por report na saída padrão. É a peça que o servidor web do supervisório vai usar.

```bash
cd gemeo/ponte_mms
make
./ponte_mms 127.0.0.1 10102         # IP e porta do IED
```

Cada linha traz `lat`, `lon`, `vel_ms`, `vbat`, `ibat`, `pbat`, `soc`, `vcel`, `icel`, `ph2`, `nivel_h2`, o estado dos relés e três tempos em ms: `rx_ms` (chegada na ponte), `gps_ms` e `bat_ms` (carimbos `t` do IED). A diferença entre eles serve para medir o atraso; entre máquinas diferentes, os relógios precisam estar sincronizados (NTP).

A ponte também aceita comandos na entrada padrão, uma linha por comando: `CMD <relé> <0|1>`, com `relé` entre `lanterna`, `motor`, `alarme`, `celula`, `tanque` e `trava`. Cada linha vira um Operate IEC 61850 no `XSWI.Pos` correspondente (o `ctlVal` vai como Dbpos, que é o tipo definido no nosso ICD) e o resultado sai como `{"cmd":...,"ligar":...,"ok":...}`.

### Supervisório web piloto

`gemeo/supervisorio_web` é a tela do gêmeo digital: mapa (OpenStreetMap) com a bike e o rastro do percurso, velocidade, potência, tensão, corrente e SoC da bateria, dados do H2, estado dos relés e o atraso estimado do IED até a tela. Os comandos dos relés ficam desligados até marcar "Habilitar comandos"; com `--sem-comandos`, o servidor aceita só monitoramento.

O servidor (`servidor.py`) usa só a biblioteca padrão do Python: roda a ponte MMS e repassa os dados ao navegador por Server-Sent Events. O mapa precisa de internet no navegador.

**Tudo de uma vez, em modo simulação (Linux ou WSL):**

```bash
./gemeo/iniciar_simulacao.sh
# abra http://localhost:8080 no navegador (no Windows também funciona, com o WSL 2)
```

**Com a bike de verdade** (IED na Orange Pi, porta 102):

```bash
cd gemeo/ponte_mms && make && cd ../supervisorio_web
python3 servidor.py --ied <IP da Orange Pi> --porta-ied 102 --http 8080
```

---

## Pendências conhecidas

- **Válvula de H2:** o pino wiringPi ainda não foi definido (pino físico 10).
- **`teste2026.py`:** o script se conecta como cliente na porta 2026, mas o servidor atual também é cliente dessa porta. Para testes, use `sim/instrumentacao_sim.py`, que funciona como servidor.
- **`TMVM1.MvmRteSv`:** a IEC 61850-7-4 define esse objeto com a classe SAV; no nosso modelo ele usa `MV_Generic`. Funciona, mas vale alinhar com a norma numa próxima revisão do ICD.
- **`Tensao_Barramento_Auxiliar`:** é lida do JSON e mostrada no log, mas ainda não é publicada no modelo IEC 61850.
- **`controlHandlerForBinaryOutput`:** grava o `ctlVal` recebido diretamente em `Pos.stVal`. É preciso verificar a compatibilidade de tipos (booleano × Dbpos).
- **Persistência:** o servidor unificado é ligado à SQLite (`-lsqlite3`), mas não grava dados. O registro em banco (`data_logger.c`) existe apenas em `legacy/server_ctrl_io`.

---

## Créditos e licença

- Projeto **MoveUFF** — Faculdade de Engenharia Elétrica, Universidade Federal Fluminense (UFF).
- Baseado no repositório [moveuff-persistent-libiec61850](https://github.com/JoaoGabriel-Lima/moveuff-persistent-libiec61850), de João Gabriel L. Marinho.
- Biblioteca [libiec61850](https://github.com/mz-automation/libiec61850), da MZ Automation GmbH, distribuída sob a **GNU GPL v3**. Este repositório mantém a mesma licença; veja o arquivo [`COPYING`](COPYING).
