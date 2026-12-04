#!/usr/bin/env python3
"""
Linux implementation of Fred Emmott's Audio Switcher plugin, for OpenDeck.

The upstream plugin ships only Windows and macOS binaries. This script provides
the same two actions on Linux, driving PipeWire through its PulseAudio
compatibility layer (pactl), and speaks the same property-inspector protocol as
the shipped inspector so button settings are identical across all three
platforms.

  com.fredemmott.audiooutputswitch.toggle  - swap between two devices
  com.fredemmott.audiooutputswitch.set     - make one device the default

Requires: python3 (stdlib only) and pactl, from pipewire-pulse / libpulse.
No third-party modules - the WebSocket client below is deliberately minimal so
this runs on a bare desktop with nothing installed.

Settings schema (written by the shipped property inspector, unchanged):
  direction     "output" | "input"
  role          "default" | "communication"   (no meaning on PipeWire)
  matchStrategy "ID" | "Fuzzy"
  primary       device object, primaryLabel   string
  secondary     device object, secondaryLabel string
"""

import base64
import json
import os
import re
import socket
import struct
import subprocess
import sys
import threading
import time

LOG_PREFIX = "[audioswitch-linux]"
POLL_SECONDS = 1.0

TOGGLE_ACTION = "com.fredemmott.audiooutputswitch.toggle"
SET_ACTION = "com.fredemmott.audiooutputswitch.set"


def log(msg):
    """Plugin stdout/stderr is captured into OpenDeck's per-plugin log file."""
    sys.stderr.write("%s %s\n" % (LOG_PREFIX, msg))
    sys.stderr.flush()


# --------------------------------------------------------------------------
# Minimal RFC6455 client. Only what the Stream Deck protocol needs: a single
# text channel, client-masked frames out, unmasked frames in.
# --------------------------------------------------------------------------

class WebSocket(object):
    def __init__(self, host, port):
        self.sock = socket.create_connection((host, port), timeout=10)
        self.sock.settimeout(None)
        self.lock = threading.Lock()
        self._buf = b""
        self._handshake(host, port)

    def _handshake(self, host, port):
        key = base64.b64encode(os.urandom(16)).decode("ascii")
        req = (
            "GET / HTTP/1.1\r\n"
            "Host: %s:%d\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Key: %s\r\n"
            "Sec-WebSocket-Version: 13\r\n"
            "\r\n" % (host, port, key)
        )
        self.sock.sendall(req.encode("ascii"))

        # Read headers only; any bytes past them belong to the first frame.
        while b"\r\n\r\n" not in self._buf:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise IOError("connection closed during handshake")
            self._buf += chunk
        head, _, rest = self._buf.partition(b"\r\n\r\n")
        self._buf = rest
        status = head.split(b"\r\n")[0]
        if b"101" not in status:
            raise IOError("handshake rejected: %s" % status.decode("latin1"))

    def _recv_exact(self, n):
        while len(self._buf) < n:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise IOError("connection closed")
            self._buf += chunk
        out, self._buf = self._buf[:n], self._buf[n:]
        return out

    def recv(self):
        """Return the next complete text message, or None if the peer closed."""
        payload = b""
        opcode = None
        while True:
            b0, b1 = struct.unpack("!BB", self._recv_exact(2))
            fin = b0 & 0x80
            op = b0 & 0x0F
            masked = b1 & 0x80
            length = b1 & 0x7F
            if length == 126:
                length = struct.unpack("!H", self._recv_exact(2))[0]
            elif length == 127:
                length = struct.unpack("!Q", self._recv_exact(8))[0]
            mask = self._recv_exact(4) if masked else None
            data = self._recv_exact(length) if length else b""
            if mask:
                data = bytes(c ^ mask[i % 4] for i, c in enumerate(data))

            if op == 0x8:            # close
                return None
            if op == 0x9:            # ping -> pong
                self._send_frame(0xA, data)
                continue
            if op == 0xA:            # pong
                continue

            if op != 0x0:            # first frame of a message
                opcode = op
            payload += data
            if fin:
                if opcode == 0x1:
                    return payload.decode("utf-8", "replace")
                payload = b""        # ignore binary messages
                opcode = None

    def _send_frame(self, opcode, data):
        header = struct.pack("!B", 0x80 | opcode)
        n = len(data)
        if n < 126:
            header += struct.pack("!B", 0x80 | n)
        elif n < 65536:
            header += struct.pack("!BH", 0x80 | 126, n)
        else:
            header += struct.pack("!BQ", 0x80 | 127, n)
        mask = os.urandom(4)
        masked = bytes(c ^ mask[i % 4] for i, c in enumerate(data))
        with self.lock:
            self.sock.sendall(header + mask + masked)

    def send_json(self, obj):
        self._send_frame(0x1, json.dumps(obj).encode("utf-8"))


# --------------------------------------------------------------------------
# PipeWire / PulseAudio access via pactl.
#
# Device identity is the sink/source *name* (e.g. alsa_output.pci-0000_00_1f.3
# .analog-stereo), which is stable across reboots - unlike the numeric index.
# --------------------------------------------------------------------------

class Audio(object):
    def __init__(self):
        self.json_ok = True

    def _run(self, args):
        try:
            p = subprocess.run(
                ["pactl"] + args,
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10,
            )
        except FileNotFoundError:
            log("pactl not found - install pipewire-pulse (or libpulse)")
            return None
        except Exception as e:
            log("pactl %s failed: %s" % (" ".join(args), e))
            return None
        if p.returncode != 0:
            log("pactl %s exited %d: %s"
                % (" ".join(args), p.returncode, p.stderr.decode("utf-8", "replace").strip()))
            return None
        return p.stdout.decode("utf-8", "replace")

    @staticmethod
    def _kind(direction):
        return "sources" if direction == "input" else "sinks"

    @staticmethod
    def _singular(direction):
        return "source" if direction == "input" else "sink"

    def list_devices(self, direction):
        """id -> device dict, in the shape the property inspector expects."""
        kind = self._kind(direction)
        devices = {}

        if self.json_ok:
            out = self._run(["-f", "json", "list", kind])
            if out:
                try:
                    for d in json.loads(out):
                        name = d.get("name")
                        if not name:
                            continue
                        # Monitor sources are loopbacks of outputs, not inputs.
                        if direction == "input" and name.endswith(".monitor"):
                            continue
                        props = d.get("properties") or {}
                        devices[name] = {
                            "id": name,
                            "direction": direction,
                            "displayName": d.get("description") or name,
                            "endpointName": props.get("node.nick")
                            or d.get("description") or name,
                            "interfaceName": props.get("device.description")
                            or props.get("alsa.card_name") or "",
                            "state": "connected",
                        }
                    return devices
                except ValueError as e:
                    log("could not parse pactl json (%s), falling back" % e)
            self.json_ok = False

        # Older pactl without -f json: names only, no descriptions.
        out = self._run(["list", "short", kind])
        if not out:
            return devices
        for line in out.splitlines():
            parts = line.split("\t")
            if len(parts) < 2:
                continue
            name = parts[1]
            if direction == "input" and name.endswith(".monitor"):
                continue
            devices[name] = {
                "id": name,
                "direction": direction,
                "displayName": name,
                "endpointName": name,
                "interfaceName": "",
                "state": "connected",
            }
        return devices

    def get_default(self, direction):
        out = self._run(["get-default-" + self._singular(direction)])
        return out.strip() if out else None

    def set_default(self, direction, device_id):
        singular = self._singular(direction)
        if self._run(["set-default-" + singular, device_id]) is None:
            return False
        # Move already-playing streams across, otherwise existing audio keeps
        # coming out of the old device until each app is restarted.
        kind = "sink-inputs" if direction == "output" else "source-outputs"
        move = "move-sink-input" if direction == "output" else "move-source-output"
        out = self._run(["list", "short", kind])
        if out:
            for line in out.splitlines():
                stream = line.split("\t")[0].strip()
                if stream:
                    self._run([move, stream, device_id])
        return True


# --------------------------------------------------------------------------
# Plugin
# --------------------------------------------------------------------------

class Plugin(object):
    def __init__(self, port, uuid, register_event):
        self.port = port
        self.uuid = uuid
        self.register_event = register_event
        self.audio = Audio()
        self.instances = {}          # context -> {"action":..., "settings":...}
        self.ws = None
        self.last_default = {"output": None, "input": None}

    # -- helpers ----------------------------------------------------------

    @staticmethod
    def _device_id(value):
        """Settings hold either a device object or a bare id string."""
        if isinstance(value, dict):
            return value.get("id")
        return value

    def _resolve(self, wanted, devices, strategy, label=None):
        """Map a stored device onto a currently present one."""
        if not wanted:
            return None
        if wanted in devices:
            return wanted
        if strategy == "Fuzzy":
            # Same card, different profile/port - match on the descriptive part.
            target = (label or wanted).lower()
            for dev_id, dev in devices.items():
                if dev["displayName"].lower() == target:
                    return dev_id
            for dev_id, dev in devices.items():
                if target and (target in dev["displayName"].lower()
                               or dev["displayName"].lower() in target):
                    return dev_id
        return None

    def _set_state(self, context, state):
        self.ws.send_json({
            "event": "setState",
            "context": context,
            "payload": {"state": state},
        })

    def _show_alert(self, context):
        self.ws.send_json({"event": "showAlert", "context": context})

    def _refresh_state(self, context):
        """Point the icon at whichever configured device is currently default."""
        inst = self.instances.get(context)
        if not inst:
            return
        settings = inst["settings"]
        direction = settings.get("direction", "output")
        current = self.audio.get_default(direction)
        if current is None:
            return
        devices = self.audio.list_devices(direction)
        strategy = settings.get("matchStrategy", "ID")

        primary = self._resolve(self._device_id(settings.get("primary")), devices,
                                strategy, settings.get("primaryLabel"))
        if inst["action"] == SET_ACTION:
            # State 0 is the "active" image, 1 the "inactive" one.
            self._set_state(context, 0 if current == primary else 1)
            return

        secondary = self._resolve(self._device_id(settings.get("secondary")), devices,
                                  strategy, settings.get("secondaryLabel"))
        if current == primary:
            self._set_state(context, 0)
        elif current == secondary:
            self._set_state(context, 1)

    # -- event handling ---------------------------------------------------

    def on_key(self, context):
        inst = self.instances.get(context)
        if not inst:
            return
        settings = inst["settings"]
        direction = settings.get("direction", "output")
        devices = self.audio.list_devices(direction)
        strategy = settings.get("matchStrategy", "ID")

        primary = self._resolve(self._device_id(settings.get("primary")), devices,
                                strategy, settings.get("primaryLabel"))
        secondary = self._resolve(self._device_id(settings.get("secondary")), devices,
                                  strategy, settings.get("secondaryLabel"))

        if inst["action"] == SET_ACTION:
            target = primary
        else:
            current = self.audio.get_default(direction)
            # Anything other than "already on primary" goes to primary, so a
            # button whose device was unplugged still does something sensible.
            target = secondary if current == primary else primary
            if target is None:
                target = primary or secondary

        if not target:
            log("no usable device configured for %s" % context)
            self._show_alert(context)
            return

        if self.audio.set_default(direction, target):
            log("%s -> %s" % (context, target))
            self.last_default[direction] = target
            self._refresh_state(context)
        else:
            self._show_alert(context)

    def on_send_to_plugin(self, context, action, payload):
        if (payload or {}).get("event") != "getDeviceList":
            return
        self.ws.send_json({
            "event": "sendToPropertyInspector",
            "context": context,
            "action": action,
            "payload": {
                "event": "getDeviceList",
                "outputDevices": self.audio.list_devices("output"),
                "inputDevices": self.audio.list_devices("input"),
            },
        })

    def poll_defaults(self):
        """Track changes made outside the deck so the icons stay honest."""
        while True:
            time.sleep(POLL_SECONDS)
            try:
                for direction in ("output", "input"):
                    if not any(i["settings"].get("direction", "output") == direction
                               for i in self.instances.values()):
                        continue
                    current = self.audio.get_default(direction)
                    if current != self.last_default[direction]:
                        self.last_default[direction] = current
                        for context in list(self.instances):
                            self._refresh_state(context)
            except Exception as e:
                log("poll error: %s" % e)

    def run(self):
        self.ws = WebSocket("127.0.0.1", self.port)
        self.ws.send_json({"event": self.register_event, "uuid": self.uuid})
        log("registered as %s" % self.uuid)

        threading.Thread(target=self.poll_defaults, daemon=True).start()

        while True:
            raw = self.ws.recv()
            if raw is None:
                log("socket closed, exiting")
                return
            try:
                msg = json.loads(raw)
            except ValueError:
                continue

            event = msg.get("event")
            context = msg.get("context")
            action = msg.get("action")
            payload = msg.get("payload") or {}
            settings = payload.get("settings") or {}

            try:
                if event == "willAppear":
                    self.instances[context] = {"action": action, "settings": settings}
                    self._refresh_state(context)
                elif event == "willDisappear":
                    self.instances.pop(context, None)
                elif event == "didReceiveSettings":
                    if context in self.instances:
                        self.instances[context]["settings"] = settings
                    else:
                        self.instances[context] = {"action": action, "settings": settings}
                    self._refresh_state(context)
                elif event == "keyUp":
                    if context in self.instances:
                        self.instances[context]["settings"] = settings or \
                            self.instances[context]["settings"]
                    else:
                        self.instances[context] = {"action": action, "settings": settings}
                    self.on_key(context)
                elif event == "sendToPlugin":
                    self.on_send_to_plugin(context, action, payload)
            except Exception as e:
                log("error handling %s: %s" % (event, e))


def parse_args(argv):
    """Accept -port 123, --port 123 and --port=123 alike."""
    out = {}
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg.startswith("-"):
            key = arg.lstrip("-")
            if "=" in key:
                key, value = key.split("=", 1)
            elif i + 1 < len(argv) and not argv[i + 1].startswith("-"):
                i += 1
                value = argv[i]
            else:
                value = ""
            out[key.lower()] = value
        i += 1
    return out


def main():
    args = parse_args(sys.argv[1:])
    port = args.get("port")
    uuid = args.get("pluginuuid")
    register_event = args.get("registerevent", "registerPlugin")
    if not port or not uuid:
        log("missing -port/-pluginUUID; this is launched by OpenDeck, not by hand")
        return 2

    # A dropped socket should not take the button out until restart, but nor
    # should this spin forever after OpenDeck exits - that would leave an
    # orphaned process behind on every quit.
    failures = 0
    while failures < 12:
        started = time.time()
        try:
            Plugin(int(port), uuid, register_event).run()
            return 0
        except Exception as e:
            if time.time() - started > 60:
                failures = 0     # it was up and working; this is a fresh blip
            failures += 1
            log("connection lost (%s) - retry %d/12 in 5s" % (e, failures))
            time.sleep(5)
    log("no connection after repeated retries; exiting")
    return 1


if __name__ == "__main__":
    sys.exit(main())
