"""
FC41D Monitor - STM32 kartindaki fc41d_controller projesinin izleme arayuzu.

Kart, ST-LINK sanal COM portundan (115200) duzenli olarak su satiri basar:
    $ST BLE=READY,1 WIFI=READY,1 TCP=LOST,0
Bu satir kartlari gunceller; geri kalan her satir konsola dusurulur.
Alttaki kutuya yazilan metin karta gonderilir:
  - "AT" ile basliyorsa module ham AT komutu olarak,
  - degilse bagli tasiyiciya (BLE bagliysa telefona, degilse TCP'ye) veri olarak.

Simgeler disaridan dosya olarak yuklenmez, Canvas'a cizilir (Bluetooth rune'u,
Wi-Fi yaylari, ag kuresi) - boylece tek dosya kalir, kurulum gerektirmez.

Kurulum:  pip install pyserial
Calistir: python fc41d_monitor.py
"""

import queue
import threading
import time
import tkinter as tk
from tkinter import font as tkfont
from tkinter import ttk

import serial
import serial.tools.list_ports

BAUD = 115200

# --------------------------------------------------------------------- palet
BG          = "#0f1115"   # sayfa zemini
PANEL       = "#171a21"   # kart zemini
PANEL_EDGE  = "#242936"   # kart cercevesi
PANEL_HOVER = "#1d2129"

FG          = "#e6e9ef"   # ana metin
FG_DIM      = "#798497"   # ikincil metin
FG_FAINT    = "#4b5468"   # zaman damgasi

GREEN  = "#3ddc84"
RED    = "#ff5f5f"
AMBER  = "#ffb020"
BLUE   = "#4c9aff"
PURPLE = "#c48bff"
GREY   = "#485062"

CONSOLE_BG = "#0b0d11"
CONSOLE_FG = "#c9d1d9"

SERVICES = ("BLE", "WIFI", "TCP")
TITLES   = {"BLE": "Bluetooth LE", "WIFI": "Wi-Fi", "TCP": "TCP Socket"}


def status_color(phase, connected):
    """Bagli olmak her seyin ustunde: yesil. Degilse faz ne diyorsa."""
    if connected:
        return GREEN
    return {"READY": BLUE, "STARTING": AMBER, "LOST": RED}.get(phase, GREY)


def text_on(color):
    """Zemin parlaksa koyu, koyuysa acik metin - rozet her durumda okunur kalsin."""
    r, g, b = (int(color[i:i + 2], 16) for i in (1, 3, 5))
    luminance = (0.299 * r + 0.587 * g + 0.114 * b) / 255.0
    return "#0b0f14" if luminance > 0.55 else FG


def pick_font(candidates, size, weight="normal"):
    """Sistemde bulunan ilk yazi tipini sec (makineden makineye degisir)."""
    available = set(tkfont.families())
    for name in candidates:
        if name in available:
            return (name, size, weight)
    return ("TkDefaultFont", size, weight)


def round_rect(canvas, x1, y1, x2, y2, r, **kw):
    """Koseleri yuvarlatilmis dikdortgen - tkinter'da hazir yok, poligonla ciziliyor."""
    points = [
        x1 + r, y1, x2 - r, y1, x2, y1, x2, y1 + r,
        x2, y2 - r, x2, y2, x2 - r, y2, x1 + r, y2,
        x1, y2, x1, y2 - r, x1, y1 + r, x1, y1,
    ]
    return canvas.create_polygon(points, smooth=True, **kw)


# ------------------------------------------------------------------ simgeler
# Her cizim (item_id, renk_secenegi) listesi dondurur; tek yerden renklenirler.

def draw_bluetooth(c, cx, cy, s):
    """BLE rune'u: dikey govde uzerinde carpisan iki 'V'."""
    def px(u, v):
        return cx + (u - 0.5) * s, cy + (v - 0.5) * s

    w = max(2, int(s * 0.11))
    items = [
        c.create_line(*px(0.5, 0.02), *px(0.5, 0.98), width=w, capstyle="round"),
        c.create_line(*px(0.5, 0.02), *px(0.78, 0.26), *px(0.22, 0.74),
                      width=w, capstyle="round", joinstyle="round"),
        c.create_line(*px(0.5, 0.98), *px(0.78, 0.74), *px(0.22, 0.26),
                      width=w, capstyle="round", joinstyle="round"),
    ]
    return [(i, "fill") for i in items]


def draw_wifi(c, cx, cy, s):
    """Wi-Fi: alttaki noktadan yukari acilan uc yay."""
    base_y = cy + s * 0.34
    w = max(2, int(s * 0.11))

    items = []
    for k in (0.20, 0.35, 0.50):
        r = s * k
        items.append((c.create_arc(cx - r, base_y - r, cx + r, base_y + r,
                                   start=45, extent=90, style="arc", width=w), "outline"))

    d = s * 0.075
    items.append((c.create_oval(cx - d, base_y - d, cx + d, base_y + d), "fill"))
    return items


def draw_socket(c, cx, cy, s):
    """TCP: ag kuresi (meridyen + ekvator)."""
    r = s * 0.46
    w = max(2, int(s * 0.075))

    items = [
        (c.create_oval(cx - r, cy - r, cx + r, cy + r, width=w), "outline"),
        (c.create_oval(cx - r * 0.45, cy - r, cx + r * 0.45, cy + r, width=max(1, w - 1)), "outline"),
        (c.create_line(cx - r, cy, cx + r, cy, width=max(1, w - 1)), "fill"),
        (c.create_arc(cx - r, cy - r * 1.55, cx + r, cy + r * 0.45,
                      start=200, extent=140, style="arc", width=max(1, w - 1)), "outline"),
        (c.create_arc(cx - r, cy - r * 0.45, cx + r, cy + r * 1.55,
                      start=20, extent=140, style="arc", width=max(1, w - 1)), "outline"),
    ]
    return items


DRAWERS = {"BLE": draw_bluetooth, "WIFI": draw_wifi, "TCP": draw_socket}

CARD_W, CARD_H = 214, 236


class ServiceCard(tk.Canvas):
    """Tek servisin durumu: yuvarlak kartin icinde simge, ad, rozet ve faz."""

    def __init__(self, master, name, fonts):
        super().__init__(master, width=CARD_W, height=CARD_H,
                         bg=BG, highlightthickness=0, bd=0)
        self.name = name
        self._flash_job = None
        self._last = None

        self.body = round_rect(self, 2, 2, CARD_W - 2, CARD_H - 2, 18,
                               fill=PANEL, outline=PANEL_EDGE, width=1)

        self.parts = DRAWERS[name](self, CARD_W / 2, 74, 74)

        self.create_text(CARD_W / 2, 140, text=TITLES[name], fill=FG, font=fonts["card"])

        self.pill = round_rect(self, 40, 162, CARD_W - 40, 190, 14, fill=GREY, outline="")
        self.pill_text = self.create_text(CARD_W / 2, 176, text="---",
                                          fill="#0d1117", font=fonts["pill"])

        self.phase_text = self.create_text(CARD_W / 2, 209, text="-",
                                           fill=FG_DIM, font=fonts["mono_small"])

        self.update_status("-", False)

    def update_status(self, phase, connected):
        color = status_color(phase, connected)

        for item, option in self.parts:
            self.itemconfig(item, **{option: color})

        label = "CONNECTED" if connected else "DISCONNECTED"
        self.itemconfig(self.pill, fill=color)
        self.itemconfig(self.pill_text, text=label, fill=text_on(color))
        self.itemconfig(self.phase_text, text=phase)

        # Durum degisince kart cercevesi kisa sure vurgulanir - goz kacirmasin.
        now = (phase, connected)
        if self._last is not None and now != self._last:
            self._flash(color)
        self._last = now

    def _flash(self, color):
        if self._flash_job is not None:
            self.after_cancel(self._flash_job)

        self.itemconfig(self.body, outline=color, width=2)
        self._flash_job = self.after(700, self._unflash)

    def _unflash(self):
        self.itemconfig(self.body, outline=PANEL_EDGE, width=1)
        self._flash_job = None


class FlatButton(tk.Label):
    """ttk temasiyla ugrasmadan tam renk denetimi: Label + tiklama olayi."""

    def __init__(self, master, text, command, fonts,
                 bg=PANEL, fg=FG, hover=PANEL_HOVER, padx=16):
        super().__init__(master, text=text, bg=bg, fg=fg, font=fonts["ui"],
                         padx=padx, pady=7, cursor="hand2")
        self._bg, self._hover = bg, hover
        self._command = command

        self.bind("<Button-1>", lambda _e: self._command())
        self.bind("<Enter>", lambda _e: self.config(bg=self._hover))
        self.bind("<Leave>", lambda _e: self.config(bg=self._bg))

    def set_colors(self, bg, fg, hover):
        self._bg, self._hover = bg, hover
        self.config(bg=bg, fg=fg)


class MonitorApp:
    def __init__(self, root):
        self.root = root
        self.serial = None
        self.reader = None
        self.running = False
        self.lines = queue.Queue()

        self.fonts = {
            "title":      pick_font(["Segoe UI Semibold", "Segoe UI"], 15, "bold"),
            "ui":         pick_font(["Segoe UI"], 9),
            "card":       pick_font(["Segoe UI Semibold", "Segoe UI"], 11, "bold"),
            "pill":       pick_font(["Segoe UI"], 8, "bold"),
            "label":      pick_font(["Segoe UI"], 8, "bold"),
            "mono":       pick_font(["Cascadia Mono", "Consolas", "Courier New"], 10),
            "mono_small": pick_font(["Cascadia Mono", "Consolas", "Courier New"], 8),
        }

        root.title("FC41D Monitor")
        root.geometry("760x720")
        root.configure(bg=BG)
        root.minsize(690, 470)

        # SIRA ONEMLI: gonderme kutusu konsoldan ONCE paketleniyor ve alta sabitleniyor.
        # Tk daralan pencerede en son paketleneni kirpar; konsol "expand" oldugu icin
        # sonda paketlenirse gonderme kutusu ekrandan tasip kayboluyordu.
        self._build_header()
        self._build_cards()
        self._build_sender()
        self._build_console()

        self.root.after(50, self._drain)
        self.root.protocol("WM_DELETE_WINDOW", self._on_close)

    # ---------------------------------------------------------------- arayuz

    def _build_header(self):
        bar = tk.Frame(self.root, bg=BG)
        bar.pack(fill="x", padx=18, pady=(16, 6))

        left = tk.Frame(bar, bg=BG)
        left.pack(side="left")

        self.link_dot = tk.Canvas(left, width=12, height=12, bg=BG, highlightthickness=0)
        self.dot = self.link_dot.create_oval(2, 2, 10, 10, fill=RED, outline="")
        self.link_dot.pack(side="left", pady=(2, 0))

        tk.Label(left, text="FC41D MONITOR", bg=BG, fg=FG,
                 font=self.fonts["title"]).pack(side="left", padx=(8, 0))

        self.connect_btn = FlatButton(bar, "Connect", self._toggle, self.fonts,
                                      bg=GREEN, fg="#0b2418", hover="#5ae89a")
        self.connect_btn.pack(side="right")

        FlatButton(bar, "Refresh", self._refresh_ports, self.fonts,
                   fg=FG_DIM, padx=12).pack(side="right", padx=8)

        self._style_combobox()

        self.port_box = ttk.Combobox(bar, width=30, state="readonly",
                                     style="Dark.TCombobox", font=self.fonts["ui"])
        self.port_box.pack(side="right", ipady=4)

        self._refresh_ports()

    def _style_combobox(self):
        """ttk varsayilan temasi koyu zemine uymuyor (her sey griye kaciyor).
           Kutunun kendisi 'style' ile, ACILAN LISTE ise option veritabaniyla giydiriliyor -
           liste ayri bir Tk penceresi oldugu icin style'dan etkilenmiyor."""
        style = ttk.Style()
        try:
            style.theme_use("clam")   # varsayilan tema bircok rengi yok sayiyor
        except tk.TclError:
            pass

        style.configure("Dark.TCombobox",
                        fieldbackground=PANEL, background=PANEL, foreground=FG,
                        arrowcolor=FG, bordercolor=PANEL_EDGE,
                        lightcolor=PANEL_EDGE, darkcolor=PANEL_EDGE,
                        selectbackground=PANEL, selectforeground=FG,
                        padding=6, relief="flat")

        style.map("Dark.TCombobox",
                  fieldbackground=[("readonly", PANEL), ("active", PANEL_HOVER)],
                  background=[("readonly", PANEL), ("active", PANEL_HOVER)],
                  foreground=[("readonly", FG)],
                  selectbackground=[("readonly", PANEL)],
                  selectforeground=[("readonly", FG)],
                  arrowcolor=[("active", GREEN)],
                  bordercolor=[("focus", GREEN)])

        self.root.option_add("*TCombobox*Listbox.background", PANEL)
        self.root.option_add("*TCombobox*Listbox.foreground", FG)
        self.root.option_add("*TCombobox*Listbox.selectBackground", GREEN)
        self.root.option_add("*TCombobox*Listbox.selectForeground", "#0b2418")
        self.root.option_add("*TCombobox*Listbox.borderWidth", 0)

    def _build_cards(self):
        frame = tk.Frame(self.root, bg=BG)
        frame.pack(padx=12, pady=(6, 4))

        self.cards = {}
        for name in SERVICES:
            card = ServiceCard(frame, name, self.fonts)
            card.pack(side="left", padx=5)
            self.cards[name] = card

    def _build_console(self):
        head = tk.Frame(self.root, bg=BG)
        head.pack(fill="x", padx=20, pady=(10, 4))

        tk.Label(head, text="CONSOLE", bg=BG, fg=FG_DIM,
                 font=self.fonts["label"]).pack(side="left")

        FlatButton(head, "clear", self._clear, self.fonts,
                   bg=BG, fg=FG_FAINT, hover=BG, padx=6).pack(side="right")

        shell = tk.Frame(self.root, bg=PANEL_EDGE)
        shell.pack(fill="both", expand=True, padx=18)

        inner = tk.Frame(shell, bg=CONSOLE_BG)
        inner.pack(fill="both", expand=True, padx=1, pady=1)

        # height kucuk tutuluyor: "expand" zaten bos alani veriyor, ama istenen yukseklik
        # buyuk kalirsa pencere daraldiginda konsol kuculmeyi reddedip alti tasiriyor.
        self.log = tk.Text(inner, wrap="none", font=self.fonts["mono"], relief="flat",
                           height=6, background=CONSOLE_BG, foreground=CONSOLE_FG,
                           insertbackground=CONSOLE_FG, padx=12, pady=10,
                           spacing1=1, selectbackground="#264f78")
        scroll = tk.Scrollbar(inner, command=self.log.yview, bg=CONSOLE_BG,
                              troughcolor=CONSOLE_BG, activebackground=GREY,
                              relief="flat", width=10, borderwidth=0)
        self.log.config(yscrollcommand=scroll.set)

        self.log.pack(side="left", fill="both", expand=True)
        scroll.pack(side="right", fill="y")

        self.log.tag_config("zaman",  foreground=FG_FAINT)
        self.log.tag_config("komut",  foreground=BLUE)
        self.log.tag_config("cevap",  foreground="#6f7b8c")
        self.log.tag_config("veri",   foreground=GREEN)
        self.log.tag_config("gonder", foreground=AMBER)
        self.log.tag_config("olay",   foreground=PURPLE)
        self.log.tag_config("hata",   foreground=RED)
        self.log.tag_config("bilgi",  foreground=CONSOLE_FG)

    def _build_sender(self):
        frame = tk.Frame(self.root, bg=BG)
        frame.pack(side="bottom", fill="x", padx=18, pady=14)

        box = tk.Frame(frame, bg=PANEL, highlightbackground=PANEL_EDGE,
                       highlightthickness=1)
        box.pack(side="left", fill="x", expand=True)

        tk.Label(box, text="›", bg=PANEL, fg=GREEN,
                 font=self.fonts["mono"]).pack(side="left", padx=(12, 4))

        self.entry = tk.Entry(box, font=self.fonts["mono"], bg=PANEL, fg=FG,
                              insertbackground=GREEN, relief="flat",
                              highlightthickness=0)
        self.entry.pack(side="left", fill="x", expand=True, ipady=9, padx=(0, 10))
        self.entry.bind("<Return>", lambda _e: self._send())

        FlatButton(frame, "Send", self._send, self.fonts,
                   bg=GREEN, fg="#0b2418", hover="#5ae89a", padx=22).pack(side="left", padx=(10, 0))

    # ------------------------------------------------------------ seri port

    def _refresh_ports(self):
        ports = list(serial.tools.list_ports.comports())
        self.port_box["values"] = [f"{p.device} - {p.description}" for p in ports]

        if not ports:
            return

        pick = next((i for i, p in enumerate(ports)
                     if "STLink" in p.description or "ST-Link" in p.description
                     or "STMicro" in p.description), 0)
        self.port_box.current(pick)

    def _toggle(self):
        self._disconnect() if self.serial else self._connect()

    def _connect(self):
        choice = self.port_box.get()
        if not choice:
            self._log("no port selected", "hata")
            return

        device = choice.split(" - ")[0]
        try:
            self.serial = serial.Serial(device, BAUD, timeout=0.2)
        except serial.SerialException as err:
            self._log(f"cannot open {device}: {err}", "hata")
            self.serial = None
            return

        self.running = True
        self.reader = threading.Thread(target=self._read_loop, daemon=True)
        self.reader.start()

        self.connect_btn.config(text="Disconnect")
        self.connect_btn.set_colors(PANEL, FG, PANEL_HOVER)
        self.link_dot.itemconfig(self.dot, fill=GREEN)
        self._log(f"{device} @ {BAUD} baud", "bilgi")

    def _disconnect(self):
        self.running = False
        if self.serial:
            try:
                self.serial.close()
            except serial.SerialException:
                pass
            self.serial = None

        self.connect_btn.config(text="Connect")
        self.connect_btn.set_colors(GREEN, "#0b2418", "#5ae89a")
        self.link_dot.itemconfig(self.dot, fill=RED)

        for card in self.cards.values():
            card.update_status("-", False)

    def _read_loop(self):
        """Ayri is parcacigi: porttan okur, kuyruga birakir (arayuze DOKUNMAZ)."""
        buf = b""
        while self.running and self.serial:
            try:
                chunk = self.serial.read(256)
            except serial.SerialException:
                break

            if not chunk:
                continue

            buf += chunk
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                self.lines.put(raw.decode("utf-8", errors="replace").rstrip("\r"))

    def _send(self):
        text = self.entry.get().strip()
        if not text:
            return
        if not self.serial:
            self._log("not connected", "hata")
            return

        try:
            self.serial.write((text + "\n").encode("utf-8"))
        except serial.SerialException as err:
            self._log(f"write failed: {err}", "hata")
            return

        # Yerel yanki: uygulamanin porta YAZDIGINI gosterir. Bunun ardindan karttan
        # [GONDER] satiri gelmezse sorun PC->kart yonundedir.
        self._log(f"› {text}", "gonder")
        self.entry.delete(0, "end")

    # -------------------------------------------------------------- satirlar

    def _drain(self):
        """Arayuz is parcaciginda: kuyrugu bosalt. Tkinter tek parcaciklidir."""
        while True:
            try:
                line = self.lines.get_nowait()
            except queue.Empty:
                break
            self._handle(line)

        self.root.after(50, self._drain)

    def _handle(self, line):
        if line.lstrip().startswith("$ST"):
            self._apply_state(line.lstrip())
            return                      # makine satiri: konsola dusurme

        stripped = line.lstrip()
        tag = "bilgi"

        if line.startswith("[VERI]"):
            tag = "veri"
        elif line.startswith("[GONDER]"):
            tag = "gonder"
        elif "VAZGECTI" in line or "ERROR" in line:
            tag = "hata"
        elif stripped.startswith(">>"):
            tag = "komut"
        elif stripped.startswith("<<"):
            tag = "cevap"
        elif line.startswith("["):
            tag = "olay"

        self._log(line, tag)

    def _apply_state(self, line):
        """$ST BLE=READY,1 WIFI=STARTING,0 TCP=IDLE,0"""
        for token in line.split()[1:]:
            if "=" not in token:
                continue

            name, _, value = token.partition("=")
            phase, _, connected = value.partition(",")

            card = self.cards.get(name)
            if card:
                card.update_status(phase, connected == "1")

    def _log(self, text, tag):
        self.log.insert("end", time.strftime("%H:%M:%S  "), "zaman")
        self.log.insert("end", text + "\n", tag)

        if int(self.log.index("end-1c").split(".")[0]) > 600:
            self.log.delete("1.0", "200.0")

        self.log.see("end")

    def _clear(self):
        self.log.delete("1.0", "end")

    def _on_close(self):
        self._disconnect()
        self.root.destroy()


if __name__ == "__main__":
    root = tk.Tk()
    MonitorApp(root)
    root.mainloop()
