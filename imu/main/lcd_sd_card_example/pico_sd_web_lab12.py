#!/usr/bin/env python3
import argparse
import csv
import glob
import html
import io
import mimetypes
import os
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import quote, unquote, urlparse

import cv2
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import serial


SESSION_RE = re.compile(r"^(\d{8}_\d{6})_(.+)$")


class PicoLink:
    def __init__(self, port=None):
        self.port = port
        self.ser = None
        self.lock = threading.Lock()

    def _detect(self):
        if self.port:
            return self.port
        ports = sorted(glob.glob("/dev/ttyACM*")) + sorted(glob.glob("/dev/ttyUSB*"))
        if not ports:
            raise RuntimeError("Aucun Pico trouvé dans /dev/ttyACM* ou /dev/ttyUSB*")
        return ports[0]

    def _connect(self):
        if self.ser and self.ser.is_open:
            return
        self.ser = serial.Serial(self._detect(), 115200, timeout=0.25, write_timeout=2)
        time.sleep(0.2)
        self.ser.reset_input_buffer()

    def _tagged(self, deadline):
        while time.monotonic() < deadline:
            raw = self.ser.readline()
            if not raw:
                continue
            line = raw.decode("utf-8", "replace").strip()
            if line.startswith("PICOFS|"):
                return line
        raise TimeoutError("Pas de réponse du Pico")

    def list_files(self):
        with self.lock:
            self._connect()
            self.ser.reset_input_buffer()
            self.ser.write(b"PICOFS LIST\n")
            self.ser.flush()

            deadline = time.monotonic() + 8
            while True:
                line = self._tagged(deadline)
                if line == "PICOFS|BEGIN|LIST":
                    break
                if line.startswith("PICOFS|ERROR|"):
                    raise RuntimeError(line)

            files = []
            while True:
                line = self._tagged(deadline)
                if line == "PICOFS|END|LIST":
                    return files
                if line.startswith("PICOFS|ERROR|"):
                    raise RuntimeError(line)

                parts = line.split("|", 3)
                if len(parts) == 4 and parts[1] == "FILE":
                    files.append({"name": parts[2], "size": int(parts[3])})

    def get_file(self, name):
        if any(x in name for x in ("\n", "\r", "/", "\\")):
            raise ValueError("Nom invalide")

        with self.lock:
            self._connect()
            self.ser.reset_input_buffer()
            self.ser.write(f"PICOFS GET {name}\n".encode("utf-8"))
            self.ser.flush()

            deadline = time.monotonic() + 15
            while True:
                line = self._tagged(deadline)
                if line.startswith("PICOFS|ERROR|"):
                    raise RuntimeError(line)
                if line.startswith("PICOFS|BEGIN|FILE|"):
                    parts = line.split("|", 4)
                    if len(parts) != 5 or parts[3] != name:
                        raise RuntimeError("Entête invalide")
                    size = int(parts[4])
                    break

            data = bytearray()
            while len(data) < size:
                chunk = self.ser.read(min(4096, size - len(data)))
                if chunk:
                    data.extend(chunk)
                    deadline = time.monotonic() + 15
                elif time.monotonic() > deadline:
                    raise TimeoutError("Transfert interrompu")

            return bytes(data)


def decode_gray(bmp_bytes):
    arr = np.frombuffer(bmp_bytes, np.uint8)
    image = cv2.imdecode(arr, cv2.IMREAD_GRAYSCALE)
    if image is None:
        raise ValueError("Image BMP illisible")
    return image


def png_bytes(image):
    ok, encoded = cv2.imencode(".png", image)
    if not ok:
        raise RuntimeError("Impossible d'encoder le PNG")
    return encoded.tobytes()


def canny_from_bmp(bmp_bytes):
    gray = decode_gray(bmp_bytes)
    # Valeurs usuelles, faciles à modifier dans le script.
    edges = cv2.Canny(gray, 50, 150)
    return png_bytes(edges)


def parse_mcu_fft(text):
    freq, mag = [], []
    reader = csv.DictReader(io.StringIO(text))
    if not reader.fieldnames:
        return np.array([]), np.array([])
    for row in reader:
        try:
            freq.append(float(row["freq"]))
            mag.append(float(row["magnitude"]))
        except (KeyError, TypeError, ValueError):
            continue
    return np.asarray(freq), np.asarray(mag)


def fft_plot_from_bmp(bmp_bytes, mcu_text=None):
    gray = decode_gray(bmp_bytes).astype(np.float32) / 255.0

    y = gray.shape[0] // 2
    if gray.shape[1] < 256:
        raise ValueError("Largeur image < 256 pixels")

    x = gray[y, :256]
    window = np.hamming(256).astype(np.float32)
    spectrum = np.fft.rfft(x * window)

    # Même convention pour les deux côtés : amplitude brute |FFT|.
    pc_mag = np.abs(spectrum)
    pc_freq = np.fft.rfftfreq(256, d=1.0)  # cycles/pixel

    fig = plt.figure(figsize=(8, 4.6))
    ax = fig.add_subplot(111)
    ax.plot(pc_freq, pc_mag, label="PC NumPy", linewidth=1.8)

    metrics = ""
    if mcu_text:
        mcu_freq, mcu_mag = parse_mcu_fft(mcu_text)
        if len(mcu_freq) and len(mcu_mag):
            ax.plot(mcu_freq, mcu_mag, label="MCU", linewidth=1.2)
            n = min(len(pc_mag), len(mcu_mag))
            rmse = float(np.sqrt(np.mean((pc_mag[:n] - mcu_mag[:n]) ** 2)))
            maxerr = float(np.max(np.abs(pc_mag[:n] - mcu_mag[:n])))
            metrics = f"RMSE FFT={rmse:.6g} | max error={maxerr:.6g}"

    ax.set_title("FFT spatiale — ligne centrale, N=256")
    ax.set_xlabel("Fréquence spatiale (cycles/pixel)")
    ax.set_ylabel("Magnitude")
    ax.grid(True, alpha=0.25)
    ax.legend()
    if metrics:
        ax.text(0.01, 0.02, metrics, transform=ax.transAxes, fontsize=8)

    fig.tight_layout()
    buffer = io.BytesIO()
    fig.savefig(buffer, format="png", dpi=130)
    plt.close(fig)
    return buffer.getvalue()


def group_sessions(files):
    sessions = {}
    other = []

    for item in files:
        m = SESSION_RE.match(item["name"])
        if not m:
            other.append(item)
            continue
        sid, suffix = m.groups()
        sessions.setdefault(sid, {})[suffix] = item

    return dict(sorted(sessions.items(), reverse=True)), other


class App:
    def __init__(self, pico):
        self.pico = pico

    @staticmethod
    def human(n):
        if n < 1024:
            return f"{n} o"
        if n < 1024 * 1024:
            return f"{n / 1024:.1f} Ko"
        return f"{n / (1024 * 1024):.1f} Mo"

    def _text_file(self, name):
        try:
            return self.pico.get_file(name).decode("utf-8", "replace")
        except Exception as exc:
            return f"Erreur: {exc}"

    def page(self):
        try:
            files = self.pico.list_files()
            err = ""
        except Exception as exc:
            files = []
            err = '<div class="err">' + html.escape(str(exc)) + "</div>"

        sessions, other = group_sessions(files)
        blocks = []

        for sid, parts in sessions.items():
            raw_item = parts.get("raw.bmp")
            sobel_item = parts.get("sobel.bmp")
            stats_item = parts.get("stats.csv")
            quant_item = parts.get("quant_metrics.csv")
            fft_item = parts.get("fft_mcu.txt")

            images = []

            if raw_item:
                raw_name = raw_item["name"]
                raw_href = "/file/" + quote(raw_name)
                images.append(
                    '<div class="imgcard"><h3>Raw</h3>'
                    f'<img src="{raw_href}" alt="Raw {html.escape(sid)}">'
                    f'<a href="{raw_href}?download=1">Télécharger</a></div>'
                )

                canny_href = "/analysis/canny/" + quote(raw_name)
                images.append(
                    '<div class="imgcard"><h3>Canny — PC</h3>'
                    f'<img src="{canny_href}" alt="Canny {html.escape(sid)}">'
                    '<span>OpenCV Canny(50,150)</span></div>'
                )

            if sobel_item:
                sobel_href = "/file/" + quote(sobel_item["name"])
                images.insert(
                    1,
                    '<div class="imgcard"><h3>Sobel — MCU</h3>'
                    f'<img src="{sobel_href}" alt="Sobel {html.escape(sid)}">'
                    f'<a href="{sobel_href}?download=1">Télécharger</a></div>'
                )

            details = []
            if stats_item:
                details.append(
                    "<details><summary>Statistiques MCU</summary><pre>"
                    + html.escape(self._text_file(stats_item["name"]))
                    + "</pre></details>"
                )

            if quant_item:
                details.append(
                    "<details><summary>Quantification / erreurs MCU</summary><pre>"
                    + html.escape(self._text_file(quant_item["name"]))
                    + "</pre></details>"
                )

            fft_html = ""
            if raw_item:
                fft_href = "/analysis/fft/" + quote(raw_item["name"])
                fft_html = (
                    '<div class="fft"><h3>FFT : PC NumPy'
                    + (" + MCU" if fft_item else "")
                    + '</h3>'
                    f'<img src="{fft_href}" alt="FFT {html.escape(sid)}"></div>'
                )

            extras = []
            for suffix, item in sorted(parts.items()):
                if suffix in {"raw.bmp", "sobel.bmp", "stats.csv", "quant_metrics.csv", "fft_mcu.txt"}:
                    continue
                href = "/file/" + quote(item["name"])
                extras.append(
                    f'<a href="{href}?download=1">{html.escape(suffix)} ({self.human(item["size"])})</a>'
                )

            extras_html = ""
            if extras:
                extras_html = '<div class="extras">' + " ".join(extras) + "</div>"

            blocks.append(
                '<section class="session">'
                f'<h2>{html.escape(sid)}</h2>'
                '<div class="images">' + "".join(images) + "</div>"
                + fft_html
                + "".join(details)
                + extras_html
                + "</section>"
            )

        if not blocks:
            blocks.append("<p>Aucune session Lab 1_2 trouvée. "
                          "Les noms doivent commencer par YYYYMMDD_HHMMSS_.</p>")

        return """<!doctype html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Pico Lab 1_2 Viewer</title>
<style>
body{font-family:system-ui;margin:0;background:#111;color:#eee}
header{padding:16px 20px;border-bottom:1px solid #333;display:flex;justify-content:space-between;position:sticky;top:0;background:#111e;z-index:5}
main{max-width:1250px;margin:auto;padding:20px}
.session{border:1px solid #333;border-radius:14px;padding:16px;margin-bottom:22px;background:#181818}
.images{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:14px}
.imgcard{display:flex;flex-direction:column;gap:8px}
.imgcard h3,.fft h3{margin:4px 0}
.imgcard img{width:100%;aspect-ratio:7/6;object-fit:contain;background:#fff;border-radius:8px}
.fft img{width:100%;max-width:850px;background:#fff;border-radius:8px}
a{color:#8ec5ff}
pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#0d0d0d;padding:12px;border-radius:8px}
details{margin-top:12px}
summary{cursor:pointer}
.extras{display:flex;flex-wrap:wrap;gap:12px;margin-top:12px}
.err{background:#4a2222;padding:12px;border-radius:8px;margin-bottom:16px}
button{padding:8px 12px}
</style>
</head>
<body>
<header><strong>Pico — Lab 1_2 Data Pre-processing</strong><button onclick="location.reload()">Actualiser</button></header>
<main>""" + err + "".join(blocks) + """</main>
</body>
</html>"""

    def matching_mcu_fft(self, raw_name):
        if not raw_name.endswith("_raw.bmp"):
            return None
        name = raw_name[:-len("_raw.bmp")] + "_fft_mcu.txt"
        try:
            return self.pico.get_file(name).decode("utf-8", "replace")
        except Exception:
            return None


def handler_factory(app):
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            u = urlparse(self.path)

            if u.path == "/":
                payload = app.page().encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)
                return

            if u.path.startswith("/file/"):
                name = unquote(u.path[len("/file/"):])
                try:
                    data = app.pico.get_file(name)
                except Exception as exc:
                    self._error(502, str(exc))
                    return

                ctype = mimetypes.guess_type(name)[0] or "application/octet-stream"
                self.send_response(200)
                self.send_header("Content-Type", ctype)
                self.send_header("Content-Length", str(len(data)))
                if u.query == "download=1":
                    self.send_header("Content-Disposition", f'attachment; filename="{name}"')
                self.end_headers()
                self.wfile.write(data)
                return

            if u.path.startswith("/analysis/canny/"):
                raw_name = unquote(u.path[len("/analysis/canny/"):])
                try:
                    data = canny_from_bmp(app.pico.get_file(raw_name))
                except Exception as exc:
                    self._error(500, str(exc))
                    return
                self._png(data)
                return

            if u.path.startswith("/analysis/fft/"):
                raw_name = unquote(u.path[len("/analysis/fft/"):])
                try:
                    raw = app.pico.get_file(raw_name)
                    mcu = app.matching_mcu_fft(raw_name)
                    data = fft_plot_from_bmp(raw, mcu)
                except Exception as exc:
                    self._error(500, str(exc))
                    return
                self._png(data)
                return

            self.send_error(404)

        def _png(self, data):
            self.send_response(200)
            self.send_header("Content-Type", "image/png")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def _error(self, status, message):
            payload = message.encode("utf-8", "replace")
            self.send_response(status)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)

        def log_message(self, fmt, *args):
            print("[web]", fmt % args)

    return Handler


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", default=os.environ.get("PICO_PORT"))
    parser.add_argument("--http-port", type=int, default=8080)
    args = parser.parse_args()

    pico = PicoLink(args.port)
    server = ThreadingHTTPServer(
        ("0.0.0.0", args.http_port),
        handler_factory(App(pico))
    )

    print(f"Interface: http://127.0.0.1:{args.http_port}")
    print("Canny PC + FFT NumPy activés.")
    server.serve_forever()
