# SPDX-License-Identifier: GPL-3.0-or-later
"""Double-click to let HyperViper Launcher get updates from this PC. Close the window to stop."""
import os, queue, sys, threading, time, tkinter as tk
from tkinter import messagebox, simpledialog
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "pc"))
root = tk.Tk()
root.withdraw()
try:
    import hyperviper_server as hv
    import publish
except ImportError:
    messagebox.showerror("HyperViper Server", "One Python package is missing. Run this, then try again:\n\npip install cryptography")
    sys.exit(1)

BG, CARD, TEXT, DIM, PURPLE = "#0b0612", "#180e28", "#f3eaff", "#9d8bb8", "#8c28e6"
messages = queue.Queue()
builders = hv.builders(messages.put)
try:
    hv.start(builders, log=messages.put)
except OSError:
    messagebox.showerror("HyperViper Server", "HyperViper Server is already running.")
    sys.exit(1)

root.title("HyperViper Server")
root.configure(bg=BG)
root.geometry("580x500")
root.minsize(440, 400)
tk.Label(root, text="HyperViper Server", bg=BG, fg=TEXT, font=("Segoe UI Semibold", 20)).pack(anchor="w", padx=24, pady=(20, 0))
tk.Label(root, text=f"Keep this open while you use the launcher.   {hv.local_address()}:{hv.HTTP_PORT}", bg=BG, fg=DIM,
         font=("Segoe UI", 10)).pack(anchor="w", padx=24)
rows = []
for b in builders:
    row = tk.Frame(root, bg=CARD)
    row.pack(fill="x", padx=24, pady=(14, 0) if not rows else (8, 0))
    dot = tk.Canvas(row, width=16, height=16, bg=CARD, highlightthickness=0)
    circle = dot.create_oval(2, 2, 14, 14, outline="")
    dot.pack(side="left", padx=(16, 8), pady=14)
    words = tk.Frame(row, bg=CARD)
    words.pack(side="left", fill="x", expand=True, pady=8)
    tk.Label(words, text=b.game.title, bg=CARD, fg=TEXT, font=("Segoe UI Semibold", 12), anchor="w").pack(fill="x")
    status = tk.Label(words, bg=CARD, fg=DIM, font=("Segoe UI", 10), anchor="w", justify="left", wraplength=440)
    status.pack(fill="x")
    rows.append((b, dot, circle, status))
bar = tk.Frame(root, bg=BG)
bar.pack(fill="x", padx=24, side="bottom", pady=(8, 18))


def button(text, command, color):
    tk.Button(bar, text=text, command=command, bg=color, fg=TEXT, activebackground=PURPLE, activeforeground=TEXT,
              relief="flat", bd=0, padx=16, pady=7, font=("Segoe UI Semibold", 10), cursor="hand2").pack(side="left", padx=(0, 8))


publishing = threading.Lock()


def publish_build():
    if publishing.locked():
        return
    name = publish.repository()
    if not name:
        name = (simpledialog.askstring("Publish", "Your GitHub repository, as owner/name:", parent=root) or "").strip()
        if not name:
            return
        if not publish.valid(name):
            messagebox.showerror("Publish", "It has to look like owner/name.")
            return
        (hv.KEYS / publish.SETTING).write_text(name)
    if not messagebox.askyesno("Publish", f"Send your newest builds and their source code to github.com/{name}?\n\n"
                                          "Everyone's launcher will install them."):
        return

    def work():
        with publishing:
            try:
                publish.publish(builders, name, messages.put)
            except (publish.PublishError, OSError) as e:
                messages.put(str(e))

    threading.Thread(target=work, daemon=True).start()


button("Publish to everyone", publish_build, PURPLE)
button("Build now", lambda: [threading.Thread(target=b.refresh, args=(True,), daemon=True).start() for b in builders], CARD)
for b in builders:
    button(f"{b.game.title.split()[1]} source", lambda b=b: os.startfile(b.root / "src"), CARD)
log = tk.Text(root, bg=CARD, fg=DIM, relief="flat", font=("Consolas", 9), padx=12, pady=10, state="disabled", wrap="word", height=6)
log.pack(fill="both", expand=True, padx=24, pady=(12, 0))


def tick():
    while not messages.empty():
        log.configure(state="normal")
        log.insert("end", f"{time.strftime('%H:%M:%S')}  {messages.get()}\n")
        log.see("end")
        log.configure(state="disabled")
    for builder, dot, circle, status in rows:
        color, text = {"ready": ("#2ee66b", "Ready. Launchers on this Wi-Fi get it now. Publish to send it to everyone."),
                       "building": ("#ffb020", "Compiling..."),
                       "failed": ("#ff3b4e", builder.error)}[builder.state]
        dot.itemconfigure(circle, fill=color)
        status.configure(text=text)
    root.after(200, tick)


tick()
root.deiconify()
root.mainloop()
