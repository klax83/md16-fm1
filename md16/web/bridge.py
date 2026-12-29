#!/usr/bin/env python3
"""
MD-16 v3 Companion Server + Safari WebSocket <-> USB-MIDI Bridge.
- Serves md16/web/index.html on HTTP :8090 (accessible from iPhone Safari!)
- Bridges WebSocket :8091 <-> FM-1 raw ALSA MIDI (/dev/snd/midiC*D*)
  so plain iPhone/iPad Safari controls the FM-1 with zero extra apps!
"""
import asyncio
import glob
import http.server
import os
import socketserver
import threading
import websockets

WEB_DIR = os.path.dirname(os.path.abspath(__file__))
CLIENTS = set()
MIDI_FD = None
MIDI_PATH = None


def find_fm1_midi():
    # Match ALSA rawmidi devices (prefer FM1 Community MIDI if multiple)
    devs = sorted(glob.glob("/dev/snd/midiC*D*"))
    if not devs:
        return None
    for d in devs:
        card = os.path.basename(d).split("D")[0].replace("midiC", "")
        id_path = f"/sys/class/sound/card{card}/id"
        try:
            cid = open(id_path).read().strip().lower()
            if "fm1" in cid or "midi" in cid or "m-vave" in cid or "jieli" in cid:
                return d
        except Exception:
            pass
    return devs[0]


def ensure_midi():
    global MIDI_FD, MIDI_PATH
    if MIDI_FD is not None:
        return MIDI_FD
    path = find_fm1_midi()
    if not path:
        return None
    try:
        MIDI_FD = os.open(path, os.O_RDWR | os.O_NONBLOCK)
        MIDI_PATH = path
        print(f"[BRIDGE] Opened FM-1 USB-MIDI: {path}", flush=True)
        return MIDI_FD
    except Exception as e:
        print(f"[BRIDGE] Open {path} failed: {e}", flush=True)
        MIDI_FD = None
        return None


def close_midi():
    global MIDI_FD, MIDI_PATH
    if MIDI_FD is not None:
        try:
            os.close(MIDI_FD)
        except Exception:
            pass
    MIDI_FD = None
    MIDI_PATH = None


async def write_midi_all(data: bytes) -> bool:
    """Writes full SysEx frame to non-blocking ALSA rawmidi without dropping on BlockingIOError."""
    fd = ensure_midi()
    if fd is None:
        return False
    view = memoryview(data)
    written = 0
    retries = 0
    while written < len(data):
        try:
            n = os.write(fd, view[written:])
            if n <= 0:
                await asyncio.sleep(0.002)
                retries += 1
            else:
                written += n
                retries = 0
        except BlockingIOError:
            retries += 1
            if retries > 250:  # 500 ms write stall -> drop frame, keep port open
                print("[BRIDGE] MIDI TX backpressure timeout", flush=True)
                return False
            await asyncio.sleep(0.002)
        except OSError:
            close_midi()
            return False
    return True


async def midi_reader_loop():
    """Reads SysEx frames from FM-1 USB-MIDI and broadcasts to all Safari clients."""
    buf = bytearray()
    while True:
        fd = ensure_midi()
        if fd is None:
            await asyncio.sleep(1.0)
            continue
        try:
            chunk = os.read(fd, 512)
            if chunk:
                for b in chunk:
                    if b == 0xF0:
                        buf = bytearray([0xF0])
                    elif b == 0xF7 and buf:
                        buf.append(0xF7)
                        frame = bytes(buf)
                        buf.clear()
                        if CLIENTS:
                            await asyncio.gather(
                                *(c.send(frame) for c in list(CLIENTS)),
                                return_exceptions=True,
                            )
                    elif b >= 0x80 and b < 0xF8:
                        buf.clear()
                    elif buf and b < 0x80:
                        buf.append(b)
            else:
                await asyncio.sleep(0.01)
        except BlockingIOError:
            await asyncio.sleep(0.008)
        except OSError:
            print("[BRIDGE] FM-1 USB-MIDI disconnected; waiting for reconnect...", flush=True)
            close_midi()
            await asyncio.sleep(1.0)


async def ws_handler(ws):
    CLIENTS.add(ws)
    print(f"[BRIDGE] Safari client connected ({len(CLIENTS)} total)", flush=True)
    await write_midi_all(bytes([0xF0, 0x7D, 0x4D, 0x44, 0x01, 0x7F, 0xF7]))
    try:
        async for msg in ws:
            if isinstance(msg, (bytes, bytearray)) and msg:
                await write_midi_all(bytes(msg))
    finally:
        CLIENTS.discard(ws)
        print(f"[BRIDGE] Safari client disconnected ({len(CLIENTS)} total)", flush=True)


def run_http():
    class Handler(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *args, **kwargs):
            super().__init__(*args, directory=WEB_DIR, **kwargs)
        def log_message(self, fmt, *args):
            pass

    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("0.0.0.0", 8090), Handler) as httpd:
        print("[BRIDGE] HTTP UI serving on http://0.0.0.0:8090", flush=True)
        httpd.serve_forever()


async def main():
    threading.Thread(target=run_http, daemon=True).start()
    asyncio.create_task(midi_reader_loop())
    print("[BRIDGE] WebSocket MIDI bridge listening on ws://0.0.0.0:8091", flush=True)
    async with websockets.serve(ws_handler, "0.0.0.0", 8091):
        await asyncio.Future()


if __name__ == "__main__":
    asyncio.run(main())
