#!/usr/bin/env python3
"""Real-time LED matrix simulator. Started by sim/run.py, which builds the library first.

Reads the packet lines the device echoes on its serial port (COM6), feeds them to the real
display/protocol code compiled into sim/build/f3x_sim.*, and draws the 160x64 framebuffer
in a pygame window as a matrix of circles.

Keys: S saves a PNG to sim/out/, Esc or Q quits.
"""
import argparse
import ctypes
import os
import queue
import sys
import threading
import time

import numpy as np
import pygame

SIM = os.path.dirname(os.path.abspath(__file__))
LED_FLOOR = 10  # Brightness of an unlit LED, so the grid stays visible


def load_library(path):
    lib = ctypes.CDLL(path)
    lib.sim_init.restype = None
    lib.sim_set_millis.argtypes = [ctypes.c_uint32]
    lib.sim_packet.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
    lib.sim_tick.restype = None
    lib.sim_framebuffer_ptr.restype = ctypes.POINTER(ctypes.c_uint16)
    return lib


class Clock:
    """Milliseconds since start, as a uint32 like the firmware's millis()."""

    def __init__(self):
        self._t0 = time.monotonic()

    def ms(self):
        return int((time.monotonic() - self._t0) * 1000) & 0xFFFFFFFF


def serial_reader(port, baud, out, stop, status, clock):
    """Reads lines from the serial port and queues the JSON packets with their arrival time."""
    import serial

    while not stop.is_set():
        ser = serial.Serial()
        ser.port = port
        ser.baudrate = baud
        ser.timeout = 0.2
        # The device's USB CDC only transmits while DTR is asserted. RTS stays low: toggling it
        # is what resets the ESP32
        ser.dtr = True
        ser.rts = False
        try:
            ser.open()
        except serial.SerialException as e:
            status["text"] = f"waiting for {port} ({str(e).splitlines()[0]})"
            stop.wait(1.0)
            continue

        status["text"] = f"{port} @ {baud}"
        buf = b""
        try:
            while not stop.is_set():
                data = ser.read(ser.in_waiting or 1)
                if not data:
                    continue
                buf += data
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    rx = clock.ms()  # Stamp on arrival, like the ESP-NOW callback does
                    line = line.strip()
                    if line.startswith(b"{"):
                        out.put((line, rx))
        except serial.SerialException:
            status["text"] = f"{port} lost, reconnecting"
        finally:
            ser.close()


def replay_reader(path, loop, out, stop, status, clock):
    """Feeds packets from a text file. '# wait N' pauses N seconds; other '#' lines are comments."""
    status["text"] = f"replay {os.path.basename(path)}"
    while not stop.is_set():
        with open(path, encoding="utf-8") as f:
            for raw in f:
                if stop.is_set():
                    return
                line = raw.strip()
                if line.startswith("# wait"):
                    stop.wait(float(line.split()[2]))
                elif line.startswith("{"):
                    out.put((line.encode("ascii", "replace"), clock.ms()))
                    stop.wait(0.33)  # The host sends about 3 packets per second
        if not loop:
            status["text"] = f"replay {os.path.basename(path)} finished"
            return


class LedRenderer:
    """Turns the RGB565 framebuffer into an image of round LEDs."""

    def __init__(self, width, height, scale, depth, quantise):
        self.w, self.h, self.scale = width, height, scale
        self.depth, self.quantise = depth, quantise
        # Anti-aliased circle, supersampled 4x, tiled across the whole matrix
        ss = 4
        n = scale * ss
        c = (n - 1) / 2.0
        yy, xx = np.mgrid[0:n, 0:n]
        inside = ((xx - c) ** 2 + (yy - c) ** 2) <= (0.43 * n) ** 2
        cell = inside.reshape(scale, ss, scale, ss).mean(axis=(1, 3))
        mask = np.tile(cell, (height, width))
        self.mask = (mask * 256).astype(np.uint16)[:, :, None]

    def rgb(self, fb):
        r5 = ((fb >> 11) & 31).astype(np.uint16)
        g6 = ((fb >> 5) & 63).astype(np.uint16)
        b5 = (fb & 31).astype(np.uint16)
        if self.quantise:
            levels = (1 << self.depth) - 1
            r = (r5 >> (5 - self.depth)) * 255 // levels
            g = (g6 >> (6 - self.depth)) * 255 // levels
            b = (b5 >> (5 - self.depth)) * 255 // levels
        else:
            r, g, b = r5 * 255 // 31, g6 * 255 // 63, b5 * 255 // 31
        return np.stack([r, g, b], axis=-1).astype(np.uint16)

    def render(self, fb, surface):
        led = np.maximum(self.rgb(fb), LED_FLOOR)
        big = np.repeat(np.repeat(led, self.scale, axis=0), self.scale, axis=1)
        img = ((big * self.mask) >> 8).astype(np.uint8)
        pygame.surfarray.blit_array(surface, img.swapaxes(0, 1))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--lib", required=True, help="path to the built simulator library")
    ap.add_argument("--port", default="COM6", help="serial port the device echoes packets on")
    ap.add_argument("--baud", type=int, default=19200)
    ap.add_argument("--scale", type=int, default=8, help="window pixels per LED")
    ap.add_argument("--full-colour", action="store_true", help="do not quantise to the panel's colour depth")
    ap.add_argument("--replay", metavar="FILE", help="read packets from FILE instead of the serial port")
    ap.add_argument("--loop", action="store_true", help="repeat the replay file")
    ap.add_argument("--run-for", type=float, metavar="SECS", help="exit after SECS seconds")
    ap.add_argument("--snapshot", metavar="PNG", help="save the last frame to PNG on exit")
    args = ap.parse_args()

    lib = load_library(args.lib)
    clock = Clock()
    lib.sim_set_millis(clock.ms())
    lib.sim_init()
    width, height = lib.sim_width(), lib.sim_height()
    fb = np.ctypeslib.as_array(lib.sim_framebuffer_ptr(), shape=(height, width))
    renderer = LedRenderer(width, height, args.scale, lib.sim_color_depth(), not args.full_colour)

    pygame.init()
    screen = pygame.display.set_mode((width * args.scale, height * args.scale))
    pygame.display.set_caption("F3X LED matrix simulator")

    packets = queue.Queue()
    status = {"text": "starting"}
    stop = threading.Event()
    if args.replay:
        target = (replay_reader, (args.replay, args.loop, packets, stop, status, clock))
    else:
        target = (serial_reader, (args.port, args.baud, packets, stop, status, clock))
    threading.Thread(target=target[0], args=target[1], daemon=True).start()

    count = 0
    last = None
    caption = ""
    fps = pygame.time.Clock()
    deadline = time.monotonic() + args.run_for if args.run_for else None
    running = True
    while running:
        for event in pygame.event.get():
            if event.type == pygame.QUIT:
                running = False
            elif event.type == pygame.KEYDOWN:
                if event.key in (pygame.K_ESCAPE, pygame.K_q):
                    running = False
                elif event.key == pygame.K_s:
                    os.makedirs(os.path.join(SIM, "out"), exist_ok=True)
                    path = os.path.join(SIM, "out", time.strftime("matrix_%H%M%S.png"))
                    pygame.image.save(screen, path)
                    print("saved", path)
        if deadline and time.monotonic() >= deadline:
            running = False

        lib.sim_set_millis(clock.ms())
        try:
            while True:
                line, rx = packets.get_nowait()
                lib.sim_packet(line, rx)
                count += 1
        except queue.Empty:
            pass
        lib.sim_set_millis(clock.ms())
        lib.sim_tick()

        if last is None or not np.array_equal(fb, last):
            renderer.render(fb, screen)
            last = fb.copy()
        pygame.display.flip()

        text = f"F3X LED matrix simulator - {status['text']} - {count} packets"
        if text != caption:
            pygame.display.set_caption(text)
            caption = text
        fps.tick(60)

    if args.snapshot:
        pygame.image.save(screen, args.snapshot)
        print("saved", args.snapshot)
    stop.set()
    pygame.quit()


if __name__ == "__main__":
    sys.exit(main())
