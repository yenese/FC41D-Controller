# FC41D Controller

An embedded driver layer that runs on an STM32 and drives a **Quectel FC41D** (Wi-Fi + BLE combo)
module over a single UART line using AT commands.

The goal is to fully decouple the application from the transport (BLE or TCP):
the application writes with `fc41d_app_console_write()` and receives through `received_data_cb`.
Whether that data leaves over BLE or TCP, how the link was established, and which AT command
is sent when — all of that is the driver's business.

The whole thing is built on a **non-blocking** polling loop plus a 1 ms tick.
No RTOS, no dynamic allocation (`malloc`), no DMA.

---

## Table of contents

- [What it does](#what-it-does)
- [Hardware](#hardware)
- [Directory layout](#directory-layout)
- [Architecture](#architecture)
- [Data flow](#data-flow)
- [Timing model](#timing-model)
- [The service ladder (priority order)](#the-service-ladder-priority-order)
- [AT command engine](#at-command-engine)
- [Connection state machines](#connection-state-machines)
- [Channel priority: BLE > TCP](#channel-priority-ble--tcp)
- [Public API](#public-api)
- [Callback contract](#callback-contract)
- [Configuration](#configuration)
- [Integrating into a project](#integrating-into-a-project)
- [Constants](#constants)
- [Known limits and pitfalls](#known-limits-and-pitfalls)
- [Documents](#documents)

---

## What it does

| Capability | Description |
|---|---|
| Module bring-up | Resets with `AT+QRST` at boot, disables echo, configures URCs |
| BLE server | Creates a GATT service with two characteristics, starts advertising |
| BLE data | Receives writes from the phone, sends notifications via `AT+QBLEGATTSNTFY` |
| Wi-Fi station | Clears STA mode, connects to the configured AP, waits for `GOT_IP` |
| TCP client | Opens a socket, reads incoming data with `AT+QIRD`, writes with `AT+QISEND` |
| Transport selection | BLE if a phone is connected, TCP otherwise — switches automatically |
| Error recovery | Per-command retry, timeout, back-off delay, hard reset |
| Event reporting | 10 callbacks deliver connection and data events to the application layer |

---

## Hardware

```
   ┌──────────────────────┐                    ┌────────────────────┐
   │  STM32 (Nucleo-144)  │                    │   Quectel FC41D    │
   │                      │   USART2 @115200   │                    │
   │   PA2 / TX  ─────────┼───────────────────►│  RX                │
   │   PA3 / RX  ◄────────┼────────────────────┤  TX                │
   │                      │                    │  (Wi-Fi + BLE 5.0) │
   └──────────────────────┘                    └────────────────────┘
```

- **Test platform:** STM32H753 (Nucleo-144), USART2, 115200 8N1, interrupt-driven RX.
- The driver itself is MCU-independent; only `Src/hal/uart.c` depends on the STM32 HAL
  (see [Architecture](#architecture)).

---

## Directory layout

```
fc41d-controller/
├─ Docs/
│  └─ FC41D_Test_Dokumani.pdf     Hand-verified AT command sequence for the module
└─ Src/
   ├─ api/
   │  ├─ api.h                    Public API, types, state enums, constants
   │  ├─ api.c                    The entire driver: state machines + AT engine
   │  └─ api_config.h             SSID / password / UUIDs / IP / port
   ├─ app/
   │  ├─ app.h                    Narrow application-facing interface (5 functions)
   │  └─ app.c                    The 10 callback bodies, LEDs + console output
   ├─ hal/
   │  ├─ uart.h                   uartInit / uartSendBytes
   │  └─ uart.c                   HAL wrapper + RX/Error interrupt callbacks
   └─ queue/
      ├─ queue.h                  Ring buffer interface
      └─ queue.c                  SPSC ring buffer, 2048 bytes
```

---

## Architecture

Four layers with one-way dependencies (the single exception is marked below):

```mermaid
graph TD
    MAIN["main.c<br/><i>(not in this repo — your target project)</i>"]

    subgraph APP["app/ — PRODUCT LAYER"]
        A["app.c<br/>10 callback bodies<br/>LEDs · printf · routing"]
    end

    subgraph API["api/ — DRIVER (portable, HAL-free)"]
        B["api.c / api.h<br/>service ladder · AT engine<br/>init/BLE/Wi-Fi/TCP state machines"]
        C["api_config.h<br/>SSID · UUIDs · IP · port"]
    end

    subgraph QUEUE["queue/ — DATA STRUCTURE (portable, HAL-free)"]
        D["queue.c / queue.h<br/>SPSC ring buffer · 2048 B"]
    end

    subgraph HAL["hal/ — HARDWARE (MCU-specific)"]
        E["uart.c / uart.h<br/>HAL_UART_Transmit<br/>HAL_UART_RxCpltCallback"]
    end

    MAIN -->|"fc41d_app_init()<br/>fc41d_app_polling()<br/>fc41d_app_1_ms_timer()"| A
    MAIN -->|"uartInit(&huart2)"| E
    A -->|"fc41d_api_create()<br/>fc41d_api_service_controller()"| B
    B --> C
    B --> D
    A -->|"uartSendBytes()"| E
    E -.->|"fc41d_app_rx_byte()<br/><b>deliberate reverse dependency</b>"| A

    style API fill:#1f6feb22,stroke:#1f6feb
    style QUEUE fill:#2ea04322,stroke:#2ea043
    style HAL fill:#d2992222,stroke:#d29922
    style APP fill:#a371f722,stroke:#a371f7
```

**Layer responsibilities**

| Layer | Responsibility | Portable? |
|---|---|---|
| `api/` | All FC41D protocol knowledge. AT commands, URC parsing, retries, state machines. | ✅ Only `stdint`/`stdbool`/`stddef`/`string`/`stdio` + `queue.h`. Not a single line of HAL code. |
| `queue/` | A **single-producer, single-consumer** ring buffer. The ISR writes, the main loop reads. | ✅ Fully standalone. |
| `app/` | Product logic: light an LED when an event fires, print traces, push data into a queue. | ❌ Deliberately: uses `BSP_LED_*` and `printf`. |
| `hal/` | Open the UART, write bytes, take bytes from the interrupt. | ❌ This is **the one file you rewrite** on another MCU. |

> **Why is there a `uart.c` → `app.h` reverse dependency?**
> The `HAL_UART_RxCpltCallback` signature is fixed by the HAL (`void f(UART_HandleTypeDef*)`),
> so no object pointer can be passed in. For the interrupt to hand data upward you must either
> inject a function pointer into `uart.c` or call directly. Since `uart.c` is already MCU-specific
> and will be rewritten from scratch anyway, the direct call was chosen — the indirection would
> have bought portability for a file that never travels.

---

## Data flow

### Receive path (FC41D → application)

```mermaid
sequenceDiagram
    participant M as FC41D module
    participant I as UART RX interrupt
    participant Q as rx_queue (2048 B)
    participant S as service_controller
    participant H as receive_handler
    participant A as app.c

    M->>I: byte (115200 8N1)
    Note over I: HAL_UART_RxCpltCallback
    I->>A: fc41d_app_rx_byte(byte)
    Note over A: 0x00 bytes are DROPPED<br/>rx_timer = 0
    A->>Q: queueWriteData(1 byte)

    loop main loop (~µs)
        S->>Q: queue non-empty AND rx_timer > 20 ms?
        Q-->>S: queueReadLine() → one complete line
        alt line starts with "+" (URC)
            S->>H: fc41d_receive_handler(line)
            H->>A: ble/wifi/tcp_connection_*_cb
        else line does not start with "+" (BLE payload)
            S->>H: fc41d_receive_handler(line)
            H->>A: received_data_cb(..., TRANSMIT_BLE)
        end
    end
```

Two critical points:

1. **20 ms of line silence means "the response is complete."** `rx_timer` is reset inside the ISR
   on every incoming byte. The main loop only reads a line once the line has been quiet for 20 ms.
   `queueReadLine` is **destructive** (it removes what it reads); without this gate the polling
   loop would find a single byte in the queue and shred URCs letter by letter.
2. **`0x00` bytes are never queued.** A NUL lands on the wire when the module resets; a single NUL
   at the head of the buffer makes every `strstr`/`strchr` look at an empty string and blinds
   the entire receive path.

### Transmit path (application → FC41D)

```mermaid
sequenceDiagram
    participant A as app / console
    participant TQ as tx_queue (2048 B)
    participant T as transmit_data_handler
    participant C as ble/tcp controller
    participant AT as at_command_manager
    participant U as uartSendBytes

    A->>TQ: fc41d_app_console_write(data, len)
    Note over T: on every poll
    T->>TQ: if channel is not idle → queueReadData()
    TQ-->>T: up to 511 bytes → tx_data
    alt channel == TRANSMIT_BLE
        T->>C: ble_state = BLE_SEND
        C->>AT: AT+QBLEGATTSNTFY=fff2,<payload>
    else channel == TRANSMIT_TCP
        T->>C: tcp_state = TCP_SEND
        C->>AT: AT+QISEND=0,<len>,"<payload>"
    end
    AT->>A: transmit_data_cb(...)
    A->>U: uartSendBytes(command)
```

> While `channel == TRANSMIT_IDLE` (neither BLE nor TCP up), everything written **accumulates**
> in `tx_queue`; when a transport comes up it all drains as a single message.

---

## Timing model

Three entry points, three different contexts:

```mermaid
graph LR
    subgraph ISR["Interrupt context"]
        R["UART RX IRQ<br/>→ fc41d_app_rx_byte()"]
        T["SysTick 1 ms<br/>→ fc41d_app_1_ms_timer()"]
    end
    subgraph MAIN["Main loop — never blocks"]
        P["while(1)<br/>→ fc41d_app_polling()"]
    end

    R -->|"push byte + rx_timer=0"| ST[("fc41d_main_object")]
    T -->|"increment 4 counters"| ST
    P -->|"advance the state machine one step"| ST
```

`fc41d_1_ms_timer()` only increments counters — it does no work:

| Counter | Purpose |
|---|---|
| `command.tx_data_timer` | Command timeout + inter-retry delay |
| `rx_timer` | UART frame synchronisation (20 ms of line silence) |
| `reset_timer` | How long power stays off during a hard reset |
| `tcp_wait_timer` | TCP reconnect back-off (5 s) |

The polling function does **at most one thing per pass**: either send an AT command, read a
response fragment, or process one line. There is no `HAL_Delay` or busy-wait anywhere
(the single exception being the blocking `HAL_UART_Transmit` inside `uartSendBytes`,
with a 100 ms timeout).

---

## The service ladder (priority order)

`fc41d_api_service_controller()` is the heart of the architecture. **The order is strictly
prioritised** — nothing below runs until everything above it is done:

```mermaid
flowchart TD
    START([fc41d_api_service_controller]) --> HR{hard_reset?}
    HR -->|yes| HRD["fc41d_hard_reset()"] --> RET1([return])
    HR -->|no| IN{init_state<br/>!= INIT_READY?}
    IN -->|yes| IND["fc41d_init_controller()"] --> RET2([return])
    IN -->|no| BL{ble_state<br/>!= BLE_READY?}
    BL -->|yes| BLD["fc41d_ble_connection_controller()"] --> RET3([return])
    BL -->|no| WF{wifi_state<br/>neither READY nor IDLE?}
    WF -->|yes| WFD["fc41d_wifi_connection_controller()"] --> RET4([return])
    WF -->|no| TC{tcp_state == TCP_WAIT?}
    TC -->|yes| TCW["tcp_controller()<br/><b>NO return</b> — falls through"] --> RX
    TC -->|no| TC2{"tcp_state busy<br/>and wifi READY?"}
    TC2 -->|yes| TCD["fc41d_tcp_connection_controller()"] --> RET5([return])
    TC2 -->|no| RX
    RX{"rx_queue non-empty<br/>and rx_timer > 20 ms?"} -->|yes| RXD["queueReadLine → receive_handler()"] --> TX
    RX -->|no| TX
    TX["fc41d_transmit_data_handler()"] --> END([end])

    style HRD fill:#f8514922,stroke:#f85149
    style TCW fill:#d2992222,stroke:#d29922
```

**Why a ladder?** There is exactly one UART line. If two state machines issued commands at the
same time their responses would interleave. The ladder guarantees that `at_command_manager`
has exactly **one owner** at any instant.

**Two subtleties:**

- `WIFI_IDLE` and `TCP_WAIT`/`TCP_IDLE`/`TCP_READY` do **not** block the ladder. Otherwise no
  data could be exchanged over BLE while Wi-Fi is down — because `receive_handler` sits at the
  very bottom.
- While the ladder is working (in the branches that `return`), `receive_handler` is never called.
  So that URCs arriving in that window are not lost, `at_command_manager` passes any line
  starting with `'+'` to `receive_handler` **from inside itself**. That way command responses
  and URCs share a buffer without destroying each other.

---

## AT command engine

`at_command_manager()` is a four-state machine that executes a single AT command, advancing one
step per call. Each call returns `FC41D_FAIL` (in progress), `FC41D_SUCCESS`, or
`FC41D_HARD_FAIL` (retries exhausted).

```mermaid
stateDiagram-v2
    [*] --> COMMAND_TRANSMITTING
    COMMAND_TRANSMITTING --> COMMAND_RESPONSE_RECEIVING: command put on the wire<br/>via transmit_data_cb<br/>attempt++
    COMMAND_RESPONSE_RECEIVING --> COMMAND_TRANSMITTING: expected response found<br/><b>→ FC41D_SUCCESS</b>
    COMMAND_RESPONSE_RECEIVING --> COMMAND_ATTEMPT_CONTROL: saw ERROR<br/>or timeout expired
    COMMAND_ATTEMPT_CONTROL --> COMMAND_DELAY: retries remaining
    COMMAND_ATTEMPT_CONTROL --> [*]: attempt >= max<br/><b>→ FC41D_HARD_FAIL</b>
    COMMAND_DELAY --> COMMAND_TRANSMITTING: AT_RETRY_GAP_MS (500 ms) elapsed

    note right of COMMAND_RESPONSE_RECEIVING
        · rx_timer > 20 ms gate
        · accumulates line by line via queueReadLine
        · a line starting with + is also handed
          to receive_handler (so URCs survive)
    end note
```

**Ownership-change guard:** inside `COMMAND_RESPONSE_RECEIVING`, if the `command.tx_data` pointer
differs from the command being requested (i.e. another state machine took over on the ladder),
the engine clears the buffer and starts over. This keeps a half-finished command's response from
bleeding into the new command.

**Command parameters** (each call supplies its own):

| Command | Expected response | Attempts | Timeout |
|---|---|---|---|
| `AT+QRST` | `ready` | 3 | 5000 ms |
| `AT+QECHO=0` | `OK` | 3 | 300 ms |
| `AT+QURCCFG=1` | `OK` | 3 | 300 ms |
| BLE bring-up commands | `OK` | 3 | 300 ms |
| `AT+QBLEGATTSNTFY` | `OK` | 3 | 1000 ms |
| `AT+QSTASTOP` | `OK` | 3 | 300 ms |
| `AT+QSTAAPINFO` | `+QSTASTAT:GOT_IP` | 3 | 10000 ms |
| `AT+QIOPEN` | `+QIOPEN: 0,0` | 3 | 10000 ms |
| `AT+QIRD` | `OK` | 3 | 3000 ms |
| `AT+QISEND` | `OK` | 3 | 300 ms |
| `AT+QICLOSE` | `OK` | 3 | 300 ms |

> For `AT+QRST` the expected response is `ready`, **not** `OK`. The module returns `OK` in ~49 ms
> but takes ~1200 ms to boot; trusting `OK` means sending commands to a module that is still
> booting.

---

## Connection state machines

There are three independent state variables (`ble_state`, `wifi_state`, `tcp_state`) plus a
bring-up machine (`init_state`). The ladder advances them in turn.

### 1. Bring-up — `init_state`

Runs **once** at boot and after every hard reset. Brings the module to a known starting state.

```mermaid
stateDiagram-v2
    direction LR
    [*] --> INIT_RST
    INIT_RST --> INIT_ECHO: AT+QRST → ready<br/>queues cleared<br/>channel = IDLE
    INIT_ECHO --> INIT_URC: AT+QECHO=0 → OK
    INIT_URC --> INIT_READY: AT+QURCCFG=1 → OK
    INIT_RST --> HR: HARD_FAIL
    INIT_ECHO --> HR: HARD_FAIL
    INIT_URC --> HR: HARD_FAIL
    HR: hard_reset = true
```

When `INIT_RST` succeeds, `rx_queue`/`tx_queue` are re-initialised and `channel` is cleared —
the reset drops the BLE link but the module sends no `DISCONNECTED` URC for it, so `channel`
would otherwise keep lying.

### 2. BLE — `ble_state`

```mermaid
stateDiagram-v2
    [*] --> BLE_INIT
    BLE_INIT --> BLE_SET_NAME: AT+QBLEINIT=2
    BLE_SET_NAME --> BLE_SRV: AT+QBLENAME=&lt;name&gt;
    BLE_SRV --> BLE_CHAR: AT+QBLEGATTSSRV=fff1
    BLE_CHAR --> BLE_CHAR2: AT+QBLEGATTSCHAR=fff2
    BLE_CHAR2 --> BLE_ADVPARAM: AT+QBLEGATTSCHAR=fff3
    BLE_ADVPARAM --> BLE_ADVSTART: AT+QBLEADVPARAM=150,150
    BLE_ADVSTART --> BLE_READY: AT+QBLEADVSTART → OK
    BLE_READY --> BLE_SEND: data in tx_queue<br/>and channel == TRANSMIT_BLE
    BLE_SEND --> BLE_READY: AT+QBLEGATTSNTFY<br/>(on success and on failure)
    BLE_INIT --> HR: HARD_FAIL
    BLE_ADVSTART --> HR: HARD_FAIL
    HR: hard_reset = true
```

> **`BLE_READY` does not mean "a phone is connected"** — it means "advertising has started."
> The only source of truth for connection state is the `+QBLESTAT:CONNECTED` /
> `+QBLESTAT:DISCONNECTED` URCs, which set the `channel` variable.

### 3. Wi-Fi — `wifi_state`

```mermaid
stateDiagram-v2
    [*] --> WIFI_STOP
    WIFI_STOP --> WIFI_QSTAAPINFO: AT+QSTASTOP → OK
    WIFI_QSTAAPINFO --> WIFI_READY: AT+QSTAAPINFO=&lt;ssid&gt;,&lt;pass&gt;<br/>→ +QSTASTAT:GOT_IP<br/>wifi_connection_success_cb
    WIFI_STOP --> WIFI_IDLE: HARD_FAIL → fail_cb
    WIFI_QSTAAPINFO --> WIFI_IDLE: HARD_FAIL → fail_cb
    WIFI_IDLE --> WIFI_STOP: +QSTASTAT:SCAN_NO_AP URC
    WIFI_READY --> WIFI_STOP: +QSTASTAT:SCAN_NO_AP URC<br/>(link lost)
```

`AT+QSTASTOP` is sent first because `AT+QRST` does not clear the station (STA) state thoroughly
enough; the leftover STA state rejects a fresh `QSTAAPINFO`.

### 4. TCP — `tcp_state`

```mermaid
stateDiagram-v2
    [*] --> TCP_OPEN
    TCP_OPEN --> TCP_READY: AT+QIOPEN=0,TCP,ip,port,0,0<br/>→ +QIOPEN: 0,0<br/>tcp_connection_success_cb
    TCP_OPEN --> TCP_WAIT: HARD_FAIL
    TCP_READY --> TCP_READ: +QIURC recv URC
    TCP_READ --> TCP_READY: AT+QIRD=0,1500 → OK<br/>received_data_cb(TRANSMIT_TCP)
    TCP_READ --> TCP_READ: read == 1500<br/>(more to come)
    TCP_READ --> TCP_CLOSE: HARD_FAIL
    TCP_READY --> TCP_SEND: data in tx_queue<br/>and channel == TRANSMIT_TCP
    TCP_SEND --> TCP_READY: AT+QISEND=0,&lt;len&gt;,&lt;payload&gt;
    TCP_READY --> TCP_CLOSE: BLE connected<br/>or +QSTASTAT:SCAN_NO_AP
    TCP_CLOSE --> TCP_IDLE: AT+QICLOSE, channel == BLE
    TCP_CLOSE --> TCP_WAIT: AT+QICLOSE, channel != BLE<br/>tcp_connection_fail_cb
    TCP_WAIT --> TCP_OPEN: 5000 ms elapsed
    TCP_IDLE --> TCP_OPEN: +QBLESTAT:DISCONNECTED
```

There are two distinct "not running" states and they must not be confused:

- **`TCP_WAIT`** = "I could not connect, I will retry in 5 seconds" (transient).
- **`TCP_IDLE`** = "I am deliberately down because BLE is connected" (until BLE drops).

> The last parameter of `AT+QIOPEN`, `<access_mode>`, must be **0 (buffer access mode)**.
> With `1` (direct push) the module pushes data to the UART itself and `AT+QIRD` finds the
> receive buffer empty, returning `ERROR`.

---

## Channel priority: BLE > TCP

The `channel` field is the single variable that decides which transport outgoing data leaves
through, and it is updated by the URCs handled in `receive_handler`:

```mermaid
stateDiagram-v2
    direction LR
    TRANSMIT_IDLE --> TRANSMIT_BLE: +QBLESTAT:CONNECTED<br/>(tcp_state → TCP_CLOSE)
    TRANSMIT_IDLE --> TRANSMIT_TCP: TCP socket opened<br/>(only if channel was IDLE)
    TRANSMIT_BLE --> TRANSMIT_IDLE: +QBLESTAT:DISCONNECTED<br/>(if tcp_state IDLE → TCP_OPEN)
    TRANSMIT_TCP --> TRANSMIT_BLE: +QBLESTAT:CONNECTED<br/>(tcp_state → TCP_CLOSE)
```

Rules in short:

| Event | Result |
|---|---|
| Phone connects over BLE | `channel = TRANSMIT_BLE`, TCP socket is closed (`TCP_CLOSE → TCP_IDLE`) |
| Phone disconnects | `channel = TRANSMIT_IDLE`, TCP reopens (`TCP_IDLE → TCP_OPEN`) |
| TCP opened, no BLE peer | `channel = TRANSMIT_TCP` |
| Wi-Fi AP disappears | TCP is closed, the Wi-Fi ladder restarts |

BLE takes priority because it is the local/user-facing channel and because the module shares a
single radio resource.

---

## Public API

### Driver layer — `api/api.h`

```c
fc41d_return_type_e fc41d_api_create(void *called_by_object,
                                     fc41d_main_object *self,
                                     fc41d_callbacks_t *callback);

void fc41d_api_service_controller(fc41d_main_object *self);  /* from the main loop */
void fc41d_1_ms_timer(fc41d_main_object *self);              /* from SysTick       */
```

### Application layer — `app/app.h`

```c
void fc41d_app_init(void);                                       /* once, at the top of main() */
void fc41d_app_1_ms_timer(void);                                 /* from SysTick               */
void fc41d_app_polling(void);                                    /* from while(1)              */

void fc41d_app_rx_byte(unsigned char byte);                      /* from the UART RX interrupt */
void fc41d_app_console_write(const unsigned char *data, uint16_t length);  /* send data        */
```

`app.h` contains no HAL/STM32 type at all — the application author never has to learn that a
UART is involved.

---

## Callback contract

The driver notifies the application through the 10 function pointers in `fc41d_callbacks_t`.
All of them are invoked in a **safe context** (main loop, never from an interrupt).

| Callback | When it fires |
|---|---|
| `power_enable_cb` | Inside `fc41d_api_create` and at the end of a hard reset |
| `power_disable_cb` | At the start of a hard reset |
| `transmit_data_cb` | Just before an AT command goes on the wire — **its body must call `uartSendBytes`** |
| `ble_connection_success_cb` | `+QBLESTAT:CONNECTED` |
| `ble_connection_fail_cb` | `+QBLESTAT:DISCONNECTED`, hard reset |
| `wifi_connection_success_cb` | `+QSTASTAT:GOT_IP` |
| `wifi_connection_fail_cb` | `QSTASTOP`/`QSTAAPINFO` hard fail, `SCAN_NO_AP`, hard reset |
| `tcp_connection_success_cb` | `+QIOPEN: 0,0` |
| `tcp_connection_fail_cb` | `+QIURC: "closed"`, after `QICLOSE`, hard reset |
| `received_data_cb` | A line arrived over BLE, or an `AT+QIRD` payload was decoded (the `channel` parameter tells you which) |

> `power_enable_cb` / `power_disable_cb` take one parameter (`void *api_object`) while the other
> eight take two (`called_by_object, api_object`). This asymmetry is inherited from the reference
> code; inside those two callbacks the application object is not reachable.

The `app.c` in this repo handles the callbacks as a reference implementation: green LED = BLE,
red LED = Wi-Fi, yellow LED = TCP, plus console traces such as `[BLE ] BAGLANDI`, `>> AT+...`,
`[TCP ] hello`.

---

## Configuration

Everything lives in one file: **`Src/api/api_config.h`**

```c
#define BLE_NAME        "FC41D_TEST"     /* name shown while advertising     */
#define BLE_SRV_UUID    "fff1"           /* GATT service UUID                */
#define BLE_CHAR_UUID   "fff2"           /* data characteristic (notify)     */
#define BLE_CHAR2_UUID  "fff3"           /* second characteristic            */
#define BLE_ADV_PARAM   "150,150"        /* advertising interval min,max     */

#define WIFI_SSID       "WIFI_SSID"      /* ← fill in                        */
#define WIFI_PASS       "WIFI_PASSWORD"  /* ← fill in                        */

#define TCP_HOST        "IP"             /* ← fill in                        */
#define TCP_PORT        "PORT"           /* ← fill in                        */
#define TCP_SOCK        "0"              /* socket id                        */
```

The values are kept as **strings** because AT commands are assembled at compile time through
string concatenation (`"AT+QSTAAPINFO=" WIFI_SSID "," WIFI_PASS "\r\n"`) — no runtime `snprintf`
cost and no buffer risk.

> A comma, quote, or space inside the SSID or password will break the AT syntax.

---

## Integrating into a project

**1. Add the sources.** Copy the `Src/api`, `Src/app`, `Src/hal`, `Src/queue` folders into your
project and add them to the include paths.

**2. Prepare the UART.** In CubeMX configure a USART for 115200 8N1 with its global interrupt
enabled (USART2 in the test setup).

**3. Wire up `main.c`:**

```c
#include "app/app.h"
#include "hal/uart.h"

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_USART2_UART_Init();

    fc41d_app_init();      /* FIRST: sets up the queues     */
    uartInit(&huart2);     /* THEN: enables the RX interrupt */

    while (1)
    {
        fc41d_app_polling();
    }
}
```

> **The order matters.** `uartInit` arms `HAL_UART_Receive_IT`; if a byte arrives before the
> queues exist, the ISR writes into an uninitialised queue.

**4. Hook the tick** (inside `SysTick_Handler` in `stm32h7xx_it.c`):

```c
void SysTick_Handler(void)
{
    HAL_IncTick();
    fc41d_app_1_ms_timer();
}
```

**5. Send data:**

```c
const char *msg = "hello";
fc41d_app_console_write((const unsigned char *)msg, strlen(msg));
```

This leaves over whichever transport is currently up (BLE or TCP). The application does not
need to care which.

### Dependencies

| Dependency | Where | Removable? |
|---|---|---|
| STM32 HAL (`stm32h7xx_hal.h`) | `hal/uart.c`, `hal/uart.h` | Rewrite this file for another MCU |
| `BSP_LED_*` (`main.h`) | `app/app.c` | Yes — the callback bodies are yours |
| `printf` (needs retargeting) | `app/app.c` | Yes — used only for traces |
| `api/` and `queue/` | — | **No hardware dependency at all** |

---

## Constants

Tunable values defined in `Src/api/api.h`:

| Constant | Value | Meaning |
|---|---|---|
| `QUEUE_SIZE` | 2048 | Size of the RX and TX ring buffers (`queue.h`) |
| `AT_RX_MAX` | 1600 | `rx_buffer` — multi-line responses accumulate here |
| `AT_TX_DATA_MAX` | 512 | Maximum payload sent in one go |
| `AT_TX_MAX` | 640 | Buffer for the assembled AT command (prefix + payload) |
| `AT_TCP_READ_LEN` | 1500 | `AT+QIRD` single-read size (= TCP MTU) |
| `AT_RETRY_GAP_MS` | 500 | Delay after a failed command |
| `FC41D_RESET_TIMEOUT` | 2000 | How long power stays off during a hard reset |
| `FC41D_TCP_RETRY_WAIT` | 5000 | `TCP_WAIT` duration |
| `FC41D_UART_SYNC_TIMEOUT` | 20 | "Line quiet = frame complete" threshold (ms) |

Rough RAM footprint: `fc41d_main_object` ≈ 2048 + 2048 (two queues) + 1600 + 640 + 512 ≈ **6.9 KB**.

---

## Known limits and pitfalls

Most of these were measured on hardware and accepted deliberately as design decisions.

**Protocol / module imposed**

- **A single BLE message is capped at 512 bytes.** That is the Bluetooth attribute-value ceiling,
  not our buffer. Anything larger must be split by the sending client.
- **A comma in BLE payload breaks the command.** In `AT+QBLEGATTSNTFY=<uuid>,<data>` the payload
  goes **unquoted**; every comma inside the data looks like a new parameter to the module and it
  returns `ERROR`. (No such problem on TCP — the `AT+QISEND` payload is quoted.)
- **No line terminator is appended to TCP payloads** — consecutive messages run together on the
  server side.
- **Binary data is not supported.** The receive path drops `0x00` bytes and is built on `strstr`;
  ASCII traffic is assumed.

**Risks accepted by design**

- **`queueReadLine` is destructive.** If a line arrives half-formed it gets split in two and that
  URC is lost. The 20 ms sync gate reduces this to effectively zero in practice, so simplicity
  was preferred. **That gate is load-bearing — remove it and URCs get shredded letter by letter.**
- **The only way out of `WIFI_IDLE` is a `+QSTASTAT:SCAN_NO_AP` URC.** If the Wi-Fi ladder hard-fails
  into `WIFI_IDLE` and that URC never arrives, it will not retry. (TCP has the equivalent
  `TCP_WAIT` + 5 s timer; Wi-Fi does not.)
- **`uartSendBytes` blocks.** `HAL_UART_Transmit` with a 100 ms timeout. A 1 KB command stalls the
  main loop for ~90 ms at 115200; bytes arriving during that window are saved by the RX interrupt.
- **The `printf` calls in `app.c` block too** and apply back-pressure to the receive path. Trace
  lines should be removed in a production build.
- **Single-instance assumption.** `hal/uart.c` holds one UART handle and `HAL_UART_RxCpltCallback`
  is shared across all UARTs; if a second UART is used with interrupts, `uart.c` needs a branch.

---

## Documents

- `Docs/FC41D_Test_Dokumani.pdf` — the hand-verified AT command sequence for this module.
  Where the datasheet and observed behaviour disagree, **the hand-verified sequence wins**;
  in this project, trusting the manual over the verified sequence caused three separate bugs
  (`AT+QBLEURC`, `AT+QWSCAN`, and the `AT+QIOPEN` `<access_mode>` field).

---

## Roadmap

- [ ] A retry timer for `WIFI_IDLE`, mirroring `TCP_WAIT`
- [ ] Hex form for BLE payloads (`AT+QBLEGATTSNTFY=<uuid>,<len>,<hex>`) — fixes the comma problem at the root
- [ ] Optional `\n` appended to TCP payloads
- [ ] Align the `power_enable_cb` / `power_disable_cb` signatures with the other eight
- [ ] Host-side unit tests — feasible today since `api/` is already HAL-free
