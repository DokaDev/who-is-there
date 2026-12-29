#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""One virtual machine: starts it, listens to its serial port, and asks QEMU from outside what is in it.

Runs inside the toolchain container of first-light, see tools/boot.sh. The kernel prints "ask" and waits for
a byte. At that moment QEMU is asked, so that the answers are from the time when the kernel looks.
"""
import json
import pathlib
import re
import select
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = pathlib.Path(__file__).resolve().parent
OVMF = pathlib.Path("/usr/share/OVMF")
ACCEL = {"kvm": ("host", 60), "tcg": ("max", 240)}  # name: (CPU, limit in seconds)
SUCCESS = 33

ESCAPES = re.compile(r"\x1b\[[0-9;?=]*[A-Za-z]")  # the firmware moves the cursor and clears the screen


class Failure(Exception):
    pass


class Machine:
    """Use as a context manager. QEMU never outlives the block."""

    def __init__(self, accel, order="", options=(), limit=0, echo=False):
        self.cpu, usual = ACCEL[accel]
        self.accel, self.order, self.options, self.echo = accel, order, list(options), echo
        self.limit = limit or usual
        self.lines = []    # what the kernel has printed
        self.answers = []  # one dictionary for each "ask"
        self.events = []
        self.status = None
        self.process, self.connections = None, []

    def __enter__(self):
        self.folder = tempfile.TemporaryDirectory()
        try:
            self._start(pathlib.Path(self.folder.name))
        except BaseException:
            self.__exit__()
            raise
        return self

    def __exit__(self, *_):
        if self.process and self.process.poll() is None:
            self.process.kill()
        if self.process:
            self.process.wait()
        for connection in self.connections:
            connection.close()
        self.folder.cleanup()

    def _start(self, folder):
        shutil.copy(OVMF / "OVMF_VARS_4M.fd", folder / "vars.fd")  # nothing stays from one start to the next
        servers = []
        for name in "serial", "qmp":
            server = socket.socket(socket.AF_UNIX)
            self.connections.append(server)
            server.bind(str(folder / name))
            server.listen(1)
            servers.append(server)
        # What the options say again comes later and wins.
        command = [
            "qemu-system-x86_64", "-machine", "q35", "-accel", self.accel, "-cpu", self.cpu, "-m", "256",
            "-nodefaults", "-display", "none", "-no-reboot",
            "-drive", f"if=pflash,format=raw,unit=0,readonly=on,file={OVMF}/OVMF_CODE_4M.fd",
            "-drive", f"if=pflash,format=raw,unit=1,file={folder}/vars.fd",
            "-drive", f"format=raw,snapshot=on,file={HERE}/boot.img",
            "-chardev", f"socket,id=com1,path={folder}/serial", "-serial", "chardev:com1",
            "-qmp", f"unix:{folder}/qmp", "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04", *self.options]
        if self.order:  # QEMU takes no empty text
            command += ["-fw_cfg", f"name=opt/who-is-there/order,string={self.order.replace(',', ',,')}"]
        self.end = time.monotonic() + self.limit
        self.process = subprocess.Popen(command, stdin=subprocess.DEVNULL)
        self.serial, self.qmp = (self._accept(server) for server in servers)
        self.serial_rest = self.qmp_rest = b""
        self._message()  # greeting
        self.ask("qmp_capabilities")

    def _accept(self, server):
        while time.monotonic() < self.end:
            if select.select([server], [], [], 0.1)[0]:
                connection = server.accept()[0]
                self.connections.append(connection)
                return connection
            if self.process.poll() is not None:
                raise Failure(f"QEMU did not start, status {self.process.returncode}")
        raise Failure("QEMU did not start in time")

    def _receive(self, connection):
        """Something, or nothing if the other side is gone."""
        left = self.end - time.monotonic()
        if left <= 0 or not select.select([connection], [], [], left)[0]:
            raise Failure("limit in time")
        try:
            return connection.recv(65536)
        except ConnectionResetError:
            return b""

    def _message(self):
        """Next message on QMP, None if QEMU is gone. Events are kept."""
        while b"\n" not in self.qmp_rest:
            data = self._receive(self.qmp)
            if not data:
                return None
            self.qmp_rest += data
        line, self.qmp_rest = self.qmp_rest.split(b"\n", 1)
        message = json.loads(line)
        if "event" in message:
            self.events.append(message)
        return message

    def ask(self, name, **arguments):
        self.qmp.sendall(json.dumps({"execute": name, "arguments": arguments}).encode() + b"\n")
        while message := self._message():
            if "error" in message:
                raise Failure(f"QMP {name}: {message['error']['desc']}")
            if "return" in message:
                return message["return"]
        raise Failure(f"QEMU went away during {name}")

    def ask_all(self):
        cpus = self.ask("query-cpus-fast")
        for cpu in cpus:
            cpu["apic-id"] = self.ask("qom-get", path=cpu["qom-path"], property="apic-id")
        return {"cpus": cpus, "places": self.ask("query-hotpluggable-cpus"), "pci": self.ask("query-pci")}

    def _line(self, raw):
        text = ESCAPES.sub("", raw.decode("ascii", "replace")).replace("\r", "")
        if self.echo:
            print(text, flush=True)
        self.lines.append(text)
        if text == "ask":
            self.answers.append(self.ask_all())
            self.serial.sendall(b"g")

    def run(self):
        """Until QEMU ends. The status is that of QEMU."""
        while data := self._receive(self.serial):
            *whole, self.serial_rest = (self.serial_rest + data).split(b"\n")
            for raw in whole:
                self._line(raw)
        if self.serial_rest:
            self._line(self.serial_rest)
        while self._message():
            pass
        try:
            self.status = self.process.wait(max(1, self.end - time.monotonic()))
        except subprocess.TimeoutExpired:
            raise Failure("QEMU closed its connections and did not end") from None
        return self.status

    def end_reason(self):
        """What QEMU says about the end: the reason in its event SHUTDOWN, None if the machine did not ask."""
        for event in self.events:
            if event["event"] == "SHUTDOWN" and event["data"]["guest"]:
                return event["data"]["reason"]
        return None


def main():
    accel, order, limit, *options = sys.argv[1:]
    if accel not in ACCEL:
        sys.exit("usage: machine.py kvm|tcg ORDER LIMIT [QEMU OPTIONS]")
    try:
        with Machine(accel, order, options, int(limit), echo=True) as machine:
            status = machine.run()
            print(f"QEMU ended with status {status}, {SUCCESS} is success. Reason: {machine.end_reason()}")
    except Failure as failure:
        sys.exit(f"machine.py: {failure}")
    sys.exit(status != SUCCESS)


if __name__ == "__main__":
    main()
