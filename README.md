# FC41D Controller

**A transport-independent remote command link for STM32H7 and the Quectel FC41D Wi-Fi + BLE module.**

![Platform](https://img.shields.io/badge/platform-STM32H753ZI-blue)
![Language](https://img.shields.io/badge/language-C11-green)
![Toolchain](https://img.shields.io/badge/build-STM32CubeIDE%20%7C%20make-orange)
![RTOS](https://img.shields.io/badge/RTOS-none-lightgrey)
![Heap](https://img.shields.io/badge/dynamic%20memory-none-lightgrey)

The board talks to a Quectel FC41D module over one UART with AT commands. A phone can connect
over **BLE**, or a server can connect over **TCP**. Text that arrives on either link reaches the
application in the same way. The demo application switches an LED (`ledon` / `ledoff`).

The LED is only a demo. The real problem is this: **three connections (BLE, Wi-Fi, TCP) share one
serial line.** They must not break each other, and they must recover on their own when a link drops.

---

## Table of contents

- [Features](#features)
- [Hardware](#hardware)
- [Getting started](#getting-started)
- [Usage](#usage)
- [How it works](#how-it-works)
- [Project structure](#project-structure)
- [Configuration](#configuration)
- [Memory footprint](#memory-footprint)
- [Hardware notes and limits](#hardware-notes-and-limits)
- [Project status](#project-status)

---

## Features

- **One API for two transports.** The application calls `appSend()`. The mediator picks BLE or TCP.
  BLE has priority: when a phone is connected, the TCP socket is closed.
- **Self-healing links.** Lost BLE and Wi-Fi connections are retried every 5 s. A dead TCP socket is
  closed after 3 s, and a silent socket is closed after 20 s. No user action is needed.
- **Serial AT engine.** One command at a time, with a queue (16 slots), retries, and timeouts. A
  failed step drops the rest of its own setup sequence, but never touches the other services.
- **Function-pointer state machines.** A service state *is* a function, not an enum value. Event
  dispatch is one line: `s->state(s, ev)`.
- **No RTOS, no dynamic memory.** One non-blocking main loop and a 1 ms tick. All buffers are static.
- **Live console over the ST-LINK port.** Every AT command, every module answer, and every state
  change is printed. You can also type commands and send them to the module.
- **The console can be removed with one define.** `MONITOR_ENABLED 0` saves about
  4.6 KB of flash and 2.6 KB of RAM. No other file has to change.

---

## Hardware

| Item | Value |
|---|---|
| MCU board | NUCLEO-H753ZI (STM32H753ZI) |
| Radio module | Quectel FC41D — Wi-Fi station + BLE peripheral, AT interface |
| Module link | **USART2**, 115200 8N1, interrupt RX (one byte at a time) |
| Console link | **USART3** — the ST-LINK virtual COM port, 115200 |
| LEDs | `LED_GREEN` follows the remote command, `LED_RED` turns on at boot |

Wiring: connect the module TX to the USART2 RX pin, the module RX to the USART2 TX pin, and share
GND. The module needs its own 3.3 V supply.

The console uses a **different** UART on purpose. The console shows the state of BLE, Wi-Fi and TCP,
so it must not depend on them. If BLE goes down, the message "BLE is down" cannot travel over BLE.

---

## Getting started

### 1. Requirements

- [STM32CubeIDE](https://www.st.com/en/development-tools/stm32cubeide.html) 1.14 or newer
  (the repository was built with 2.2.0)
- Python 3.8+ with `pyserial` and Tk, only for the PC console app
- A phone app such as **nRF Connect** for the BLE test, or `netcat` for the TCP test

### 2. Set your network and device data

Edit `STM32CubeIDE/Application/User/config.h`:

```c
#define BLE_NAME        "FC41D_TEST"
#define BLE_SRV_UUID    "fff1"
#define BLE_CHAR_UUID   "fff2"      /* data characteristic */
#define BLE_CHAR2_UUID  "fff3"
#define BLE_ADV_PARAM   "150,150"   /* advertising interval */

#define WIFI_SSID       "SSID"
#define WIFI_PASS       "PASSWORD"

#define TCP_HOST        "IP"
#define TCP_PORT        "PORT"
#define TCP_SOCK        "0"
```

These macros are the only place where such values exist. `at/at_commands.h` builds the AT command
strings from them at compile time.

### 3. Build

**With the IDE:** import the project and build the `Debug` configuration.

**From the command line** (this uses the makefiles that CubeIDE generates):

```bash
# add the toolchain that ships with CubeIDE to PATH (version numbers may differ)
export PATH="/c/ST/STM32CubeIDE_2.2.0/STM32CubeIDE/plugins/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.14.3.rel1.win32_1.0.100.202602081740/tools/bin:$PATH"
export PATH="/c/ST/STM32CubeIDE_2.2.0/STM32CubeIDE/plugins/com.st.stm32cube.ide.mcu.externaltools.make.win32_2.2.200.202604021615/tools/bin:$PATH"

cd STM32CubeIDE/Debug
make -j8 all
```

The build must finish with **zero warnings**.

### 4. Flash and watch

Flash `STM32CubeIDE/Debug/fc41d_controller.elf` with the IDE or with STM32CubeProgrammer.
Then open the console:

```bash
cd monitor_pc
python fc41d_monitor.py
```

The app finds the ST-LINK port by itself. You can also use any serial terminal at 115200.

After reset you should see the start-up sequence:

```
>> AT+QRST
<< OK
>> AT+QBLEINIT=2
...
>> AT+QBLEADVSTART
<< OK
[BLE ] READY
>> AT+QWSCAN
<< +QWSCAN:"MyNetwork",WPA2_AES_PSK,72,e2:a9:21:a4:60:17,6
>> AT+QSTAAPINFO=MyNetwork,secret
<< +QSTASTAT:"GOT_IP"
[WIFI] READY
```

---

## Usage

### Send a command from a phone (BLE)

1. Open nRF Connect and connect to `FC41D_TEST`.
2. Find service `fff1`, characteristic `fff2`.
3. Write the text `ledon`. The green LED turns on. `ledoff` turns it off.

### Send a command from a server (TCP)

The board opens the socket to `TCP_HOST:TCP_PORT` when Wi-Fi is up and no phone is connected.
Any listening server works:

```bash
nc -l -p 5000
ledon
```

The board also sends `PING` every 10 seconds. It does not wait for an answer. The text is only
there to keep the socket alive.

### Console output

| Line | Meaning |
|---|---|
| `>> AT+QBLEADVSTART` | command sent to the module |
| `<< +QBLESTAT:"CONNECT"` | line received from the module |
| `[VERI] BLE <- ledon` | payload that reached the application |
| `[BLE ] READY (BAGLI)` | a service changed its state |
| `$ST BLE=READY,1 WIFI=READY,1 TCP=LOST,0` | status summary, once per second |

You can also type in the console:

- A line that starts with `AT` is sent to the module as a raw AT command.
  Useful for tests. **Careful: `AT+QRST` resets the module.**
- Any other line is sent as data over the open transport (BLE first, then TCP).

### Remove the console from the build

In `monitor/monitor.h`:

```c
#define MONITOR_ENABLED  0
```

The whole file disappears from the build. `monitor.h` then provides empty macros, so `main.c`,
`stm32h7xx_it.c` and `app.c` need no change. `USART3_IRQHandler` falls back to the default handler
and `printf` is no longer linked.

---

## How it works

```mermaid
flowchart TB
    subgraph MAIN["main.c"]
        OBJ["fc41d_t g_fc41d<br/>(the only object)"]
    end

    APP["<b>app</b><br/>product rules · LED · PING"]
    MON["<b>monitor</b><br/>console · the only file with printf"]
    FC["<b>fc41d</b> (mediator)<br/>event routing · setup sequences · link rules"]
    SRV["<b>service</b> ×3<br/>ble · wifi · tcp"]
    AT["<b>at</b><br/>command queue · retry · timeout<br/>line builder · parser"]
    HAL["<b>hal/uart</b> + <b>queue</b><br/>interrupt · ring buffer"]
    HW["USART2 ⇄ FC41D module"]

    MAIN --> APP
    MAIN --> MON
    MAIN --> FC
    APP -->|commands| FC
    MON -.->|reads state| FC
    FC --> SRV
    FC --> AT
    AT --> HAL
    HAL --> HW
    HW -.->|lines| AT
    AT -.->|at_event_t| FC
    FC -.->|on_data| APP
```

### Design rules

- **Objects in C.** Every function takes `self` as its first parameter. A `struct` is an object,
  `static` means private, the header is the public interface.
- **Mediator.** The three services never include or call each other. There is one runway (the UART)
  and one control tower (`fc41d`). Services report events to the tower and take orders from it.
- **One object.** `fc41d_t g_fc41d` is defined only in `main.c`. Everything else receives a pointer.
  In a debugger there is exactly one place to look.
- **Where does a rule belong?** Keeping a link alive (retry, close a dead socket) is `fc41d`.
  Deciding who talks and when is `app`.

The main loop:

```c
fc41dInit(&g_fc41d, &huart2);   /* UART + AT engine + three services */
fc41dStart(&g_fc41d);           /* reset ritual + BLE and Wi-Fi sequences (queued) */
monitorInit(&g_fc41d);          /* after fc41dInit: atInit clears the trace hook */
appInit(&g_fc41d);              /* install the data callback */

while (1)
{
    fc41dTask(&g_fc41d);        /* run the engine, apply link rules */
    appTask(&g_fc41d);          /* apply product rules */
    monitorTask();              /* console */
}
```

SysTick, every 1 ms: `fc41dTick(&g_fc41d); appTick(); monitorTick();`

### Receive path

```
USART2 interrupt → HAL_UART_RxCpltCallback
                 → queueWriteData(&at.rx, 1 byte)     ← the ISR writes (head)
                            │
        main loop ──────────┘ queueReadData           ← the loop reads (tail)
                 → atLineFeed        bytes → one line
                 → atOnLine          trace, check for "OK" / "ERROR"
                 → atParseLine       line → at_event_t
                 → fc41dUpdateService → s->state(s, ev)
                 → on_data → app
```

The ring buffer is single producer, single consumer. Only the ISR moves `head`, only the main loop
moves `tail`. Both are `volatile`, so no lock and no disabled interrupts are needed.

`atTask()` returns **at most one event per call**. Remaining bytes stay in the queue.

The line builder never throws data away. It delivers a line in three cases: on a line break, after
30 ms of silence, or when the buffer is full.

### Transmit path

There is no byte queue for sending. There is a **command queue**:

```
atSendCmd / atSendData    copy the command (without CRLF) + expected answer, retries, timeout
        → at.queue[16]
        → atStIdle        wait 300 ms, take the first command
        → atStTransmit    uartSendBytes(command) + uartSendBytes("\r\n")
        → atStWaiting     the answer arrives through the receive path above
```

`atSendData()` does not send raw bytes. It turns the payload into a command:
BLE → `AT+QBLEGATTSNTFY=fff2,...`, TCP → `AT+QISEND=0,<len>,"...\n"`.

### State machines

The AT engine has four states in a table: `IDLE → TRANSMITTING → WAITING → ATTEMPT`.
If the expected answer arrives, the command succeeds. On `ERROR` or timeout the engine waits 500 ms
and tries again. When the retries are used up, the command fails. A failed command that is not
marked `optional` also removes the queued commands of the **same** service.

A service state is a function pointer:

```c
typedef void (*srv_state_f)(service_t *self, const at_event_t *ev);

struct service_t {
    const char  *name;
    srv_state_f  state;      /* idle / starting / ready / lost */
    bool         connected;
};
```

This removes a whole class of bugs. Example: `tcpIdle` is an **empty** function. `AT+QICLOSE` is
asynchronous, so a late `+QIURC:"closed"` can arrive after we already closed the socket. It lands in
the idle state, finds no handler, and disappears. With an enum, this case needed a manual
`if (state == IDLE) return;` guard — and a missing guard once caused a second `QICLOSE`.

### Link rules (in `fc41dTask`)

```c
ble  == bleLost  && now - ble_try  >= 5000   →  fc41dBleStart()
wifi == wifiLost && now - wifi_try >= 5000   →  fc41dWifiStart()
tcp  == tcpLost  && now - tcp_try  >= 3000   →  fc41dTcpStop()    /* close, do not open */
tcp  == tcpReady && now - tcp_rx   >= 20000  →  fc41dTcpStop()    /* silent socket */
```

Time stamps are written in `xStart()`, not at the moment of failure. So a link that worked for hours
is retried at once, and a link that keeps failing is retried at a slow rate.

> **If TCP drops, close it — do not reopen it here.** The usual cause is `+QIOPEN: <id>,553`,
> which means *"socket ID has been used"*: the socket is still open inside the module. Calling
> `QIOPEN` again without `QICLOSE` returns 553 forever. The tower only closes. The decision to open
> belongs to `app`, so the "is Wi-Fi up, is BLE first" table stays in one place.

### Product rules (in `appTask`)

1. Wi-Fi is not ready → close TCP
2. A phone is connected over BLE → close TCP
3. TCP is closed → open it
4. TCP is ready → send `PING` every 10 s

---

## Project structure

```
fc41d_controller/
├── Core/Src/main.c                 owns the object, wires the parts together
├── Core/Src/stm32h7xx_it.c         SysTick → fc41dTick / appTick / monitorTick
├── STM32CubeIDE/Application/User/
│   ├── config.h                    SSID, password, UUIDs, server address
│   ├── queue/                      SPSC ring buffer
│   ├── hal/uart.{c,h}              interrupt driver, hardware isolation
│   ├── at/
│   │   ├── at_types.h              events, sources, buffer sizes
│   │   ├── at_commands.h           every AT string in the project
│   │   ├── at_line.{c,h}           bytes → lines
│   │   ├── at_parse.{c,h}          lines → events
│   │   └── at.{c,h}                the engine (the only public header)
│   ├── service/                    service, ble_service, wifi_service, tcp_service
│   ├── mediator/fc41d.{c,h}        the tower
│   ├── app/app.{c,h}               product rules and the LED command
│   └── monitor/monitor.{c,h}       console (MONITOR_ENABLED)
├── monitor_pc/fc41d_monitor.py     PC console app (tkinter + pyserial)
└── FC41D_Teknik_Rehber.md          long technical document (Turkish)
```

---

## Configuration

Beside `config.h`, these values control timing and buffer sizes:

| Macro | File | Value | Meaning |
|---|---|---:|---|
| `BYTE_Q_SIZE` | `queue/queue.h` | 2048 | RX ring buffer |
| `AT_LINE_MAX` | `at/at_types.h` | 544 | longest incoming line |
| `AT_CMD_MAX` | `at/at_types.h` | 1152 | longest outgoing command (hex payload needs room) |
| `AT_CMD_Q_LEN` | `at/at_types.h` | 16 | command queue slots |
| `AT_T_DEFAULT` | `at/at_commands.h` | 1000 ms | normal command timeout |
| `AT_T_SCAN` | `at/at_commands.h` | 5000 ms | timeout for `AT+QWSCAN` |
| `AT_CMD_GAP_MS` | `at/at.c` | 300 ms | pause between two commands |
| `AT_RETRY_GAP_MS` | `at/at.c` | 500 ms | pause before a retry |
| `AT_LINE_GAP_MS` | `at/at_line.h` | 30 ms | silence that ends an unfinished line |
| `PING_PERIOD_MS` | `app/app.c` | 10 s | keep-alive period |
| `TCP_SILENCE_MS` | `mediator/fc41d.c` | 20 s | close a socket that says nothing |
| `MONITOR_LINE_MAX` | `monitor/monitor.c` | 515 | longest line typed in the console |

---

## Memory footprint

Measured with `-O0` and `--specs=nano.specs`:

| Build | text | data | bss |
|---|---:|---:|---:|
| `MONITOR_ENABLED 1` | 54 756 | 136 | 29 056 |
| `MONITOR_ENABLED 0` | 50 108 | 124 | 26 444 |

`g_fc41d` alone is **22 820 bytes**. Most of it is the command queue
(16 × 1176 bytes) and the 2 KB receive ring. This is not a problem on a device with 512 KB of RAM.
If you need the space, lower `AT_CMD_Q_LEN` or `AT_CMD_MAX` first.

---

## Hardware notes and limits

These were all found on real hardware:

- **BLE carries at most 512 bytes per message.** This is the Bluetooth limit for one characteristic
  value, and the module documents the same range (23–512). A 513-byte write is not split in two —
  it is **rejected**. The sender application must split long text.
- **TCP has no such limit.** The numbers 1460 and 1500 are packet sizes, not message limits.
- **A comma breaks a BLE command.** `AT+QBLEGATTSNTFY` sends the payload without quotes, and in AT
  syntax a comma separates parameters. So the driver switches to hex format when the payload
  contains `, ; = " \` or any non-printable byte. In hex format the length field is the number of
  **bytes**, not the number of hex digits: `AT+QBLEGATTSNTFY=fff2,3,313233` is correct.
- **`AT+QICLOSE` is asynchronous.** It answers `OK`, but the socket is freed later and reports
  `+QIURC:"closed"`. Every state must accept a late `closed` event safely.
- **Sending blocks.** `HAL_UART_Transmit` returns only when the bytes are out. A 1 KB command stops
  the main loop for about 90 ms at 115200 baud. This is why the receive ring is 2048 bytes.
- **A full receive queue drops bytes silently.** The ISR ignores the return value of
  `queueWriteData`. There is no overflow flag yet.
- **Wi-Fi needs a scan first.** `AT+QSTAAPINFO` looks at the scan list inside the module. If that
  list is empty, the command returns `ERROR` even when the password is correct. The sequence is
  therefore `QSTASTOP → QWSCAN → QSTAAPINFO`.

---

## Project status

Working today: BLE advertising and data, Wi-Fi connection, TCP socket with recovery, the console,
and the PC app.

Open items:

- The host tests (a fake FC41D module driven by the real main loop) still use older function names
  and need an update.
- The overflow flag for the receive queue is missing.
- `FC41D_Teknik_Rehber.md` describes an earlier version of the code. The hardware lessons in it are
  still correct, but file and function names are not. Use this README for the current design.

No license file has been chosen yet.
