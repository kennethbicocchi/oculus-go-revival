"""Run with python3 -B -m unittest discover -s scripts/magisk."""

import gzip
import hashlib
import lzma
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import prepare


def archive(entries):
    result = bytearray()
    for name, data in [*entries.items(), ("TRAILER!!!", b"")]:
        path = name.encode() + b"\0"
        fields = (1, 0o100750, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(path), 0)
        result += b"070701" + b"".join(b"%08x" % x for x in fields) + path
        result += bytes(-len(result) % 4) + data
        result += bytes(-len(result) % 4)
    return bytes(result)


def image(token, entries, dtb=b"dtb"):
    kernel = gzip.compress(b"kernel\0" + token) + b"\xd0\x0d\xfe\xed" + dtb
    ramdisk = gzip.compress(archive(entries))
    header = bytearray(prepare.PAGE)
    struct.pack_into("<8s8I", header, 0, b"ANDROID!", len(kernel), 0, len(ramdisk),
                     0, 0, 0, 0, prepare.PAGE)
    digest = hashlib.sha1()
    for section in (kernel, ramdisk, b""):
        digest.update(section + struct.pack("<I", len(section)))
    header[576:596] = digest.digest()
    return bytes(header) + kernel + bytes(-len(kernel) % prepare.PAGE) + ramdisk


class Verification(unittest.TestCase):
    def setUp(self):
        original = {"init": b"recovery init", "sbin/recovery": b"recovery"}
        self.stock = image(prepare.SKIP, original)
        self.files = dict(magiskinit=b"replacement", magisk=b"daemon")
        self.files.update({"init-ld": b"loader", "stub.apk": b"stub"})
        self.entries = dict(original, init=self.files["magiskinit"])
        self.entries[".backup/init.xz"] = lzma.compress(original["init"])
        self.entries[".backup/.magisk"] = (
            b"KEEPVERITY=true\nKEEPFORCEENCRYPT=true\nRECOVERYMODE=false\n"
            b"VENDORBOOT=false\nPREINITDEVICE=userdata\nSHA1="
            + hashlib.sha1(self.stock).hexdigest().encode() + b"\n"
        )
        for name in ("magisk", "init-ld", "stub"):
            source = "stub.apk" if name == "stub" else name
            self.entries[f"overlay.d/sbin/{name}.xz"] = lzma.compress(self.files[source])

    def check(self, token=prepare.WANT, dtb=b"dtb"):
        prepare.verify(self.stock, image(token, self.entries, dtb), self.files)

    def test_legacy_sar(self):
        self.check()

    def test_ramdisk_only(self):
        with self.assertRaisesRegex(ValueError, "legacy SAR"):
            self.check(token=prepare.SKIP)

    def test_wrong_tree(self):
        with self.assertRaisesRegex(ValueError, "device tree"):
            self.check(dtb=b"replacement")

    def test_host_binary_in_ramdisk(self):
        self.entries["overlay.d/sbin/magisk.xz"] = lzma.compress(b"x86_64")
        with self.assertRaisesRegex(ValueError, "Wrong ramdisk payload"):
            self.check()

    def test_recovery_loss(self):
        del self.entries["sbin/recovery"]
        with self.assertRaisesRegex(ValueError, "sbin/recovery"):
            self.check()

    def test_bad_config(self):
        self.entries[".backup/.magisk"] = b"RECOVERYMODE=true"
        with self.assertRaisesRegex(ValueError, "config"):
            self.check()

    def test_surprise_overlay(self):
        self.entries["overlay.d/other.rc"] = b"on boot"
        with self.assertRaisesRegex(ValueError, "additions"):
            self.check()

    def test_truncated(self):
        with self.assertRaisesRegex(ValueError, "Truncated"):
            prepare.unpack(self.stock[:-1])
        with self.assertRaisesRegex(ValueError, "ramdisk"):
            prepare.cpio(archive({})[:12])

    def test_bad_input_never_reaches_device(self):
        with tempfile.TemporaryDirectory() as tmp, patch("prepare.run_android") as adb:
            boot = Path(tmp) / "boot.img"
            boot.write_bytes(self.stock)
            with self.assertRaisesRegex(ValueError, "SHA-256"):
                prepare.prepare(boot, Path("none"), Path(tmp) / "output", "serial")
            adb.assert_not_called()

    def test_adb_failure_cleans_its_own_workspace(self):
        with patch("prepare.subprocess.check_output") as shell, patch("prepare.subprocess.run") as run:
            shell.side_effect = ["pacific", prepare.BUILD, "0", "skip_initramfs ro", "", ""]
            run.side_effect = subprocess.CalledProcessError(1, "push")
            with self.assertRaises(subprocess.CalledProcessError):
                prepare.run_android(Path("work"), "serial")
            commands = [call.args[0] for call in shell.call_args_list]
            self.assertTrue(all(cmd[:4] == ["adb", "-s", "serial", "shell"] for cmd in commands))
            directory = commands[-2][-1].split()[-1]
            self.assertRegex(directory, r"^/data/local/tmp/go-magisk-[a-f0-9]{24}$")
            self.assertEqual(commands[-1][-1], "rm -r " + directory)

    def test_adb_wrong_boot_cannot_stage_files(self):
        with patch("prepare.subprocess.check_output") as shell, patch("prepare.subprocess.run") as run:
            shell.side_effect = ["pacific", prepare.BUILD, "0", "recovery"]
            with self.assertRaisesRegex(ValueError, "normal legacy SAR boot"):
                prepare.run_android(Path("work"), "serial")
            run.assert_not_called()

    def test_patch_runner_requires_avb1_verification(self):
        runner = Path(prepare.__file__).with_name("patch.sh")
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            (work / "stock.img").touch()
            (work / "boot_patch.sh").write_text(
                'test "$1" = stock.img && $LEGACYSAR && $KEEPVERITY && $KEEPFORCEENCRYPT '
                '&& ! $RECOVERYMODE && test "$PREINITDEVICE" = userdata || abort flags\n'
                'touch new-boot.img\n')
            boot = work / "magiskboot"
            boot.write_text('#!/bin/sh\ntest "$1" = verify && test -f "$2"\n')
            boot.chmod(0o700)
            subprocess.run(["sh", str(runner)], cwd=work, check=True)
            boot.write_text("#!/bin/sh\nexit 1\n")
            failed = subprocess.run(["sh", str(runner)], cwd=work, capture_output=True)
            self.assertNotEqual(failed.returncode, 0)
            self.assertIn(b"AVB1", failed.stderr)
