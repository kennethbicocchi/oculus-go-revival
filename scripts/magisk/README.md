# Magisk on stock unlocked Pacific

**Experimental.** This builds a boot image and the matching Magisk environment for
Meta's unlocked Android 7.1.1 build `20480400000200000`. It leaves `system` alone.
A successful build checks the files. It cannot establish that a particular
headset boots, runs `magiskd`, or displays the superuser permission dialog.

## Why a ramdisk patch alone fails

The official OTA contains one `skip_initramfs` option name at offset
`0x012cd25e` in the decompressed kernel. The boot header's command line
doesn't contain it. The argument appears in `aboot` alongside the
`androidboot.slot_suffix=` and `rootwait` fragments for normal boot.

Magisk's [legacy SAR patch](https://github.com/topjohnwu/Magisk/blob/v30.7/scripts/boot_patch.sh)
renames that kernel option to `want_initramfs`. This lets the kernel load the
ramdisk, leaving `skip_initramfs` visible to
[magiskinit](https://github.com/topjohnwu/Magisk/blob/v30.7/native/src/init/init.rs).
Magisk uses that argument to mount the active system partition as root.
Removing it can take the recovery path instead, since this ramdisk also
contains `sbin/recovery`.

[OpenPacific](https://github.com/Poket-Jony/open-pacific#root) reports
success with legacy SAR and a populated Magisk environment on its modified
system. This recipe targets the original system. It retains the stock fstab
flags for verification and file encryption, leaves Android package signatures
alone and grants no automatic superuser access. A modified system image is
outside its scope. Root changes the trust model even with those fstab flags.

## Build

Use Python 3.9+, [payload-dumper-go](https://github.com/ssut/payload-dumper-go)
and the official [Magisk 30.7 APK](https://github.com/topjohnwu/Magisk/releases/tag/v30.7).
Start from the directory containing Meta's inner `unlocked_build.zip` outside
the checkout. Keep that zip intact for recovery. Use a new output directory.

```sh
payload-dumper-go -p boot -o original unlocked_build.zip
curl -fL -o Magisk-v30.7.apk https://github.com/topjohnwu/Magisk/releases/download/v30.7/Magisk-v30.7.apk
tool=/path/to/oculus-go-revival/scripts/magisk/prepare.py
python3 "$tool" original/boot.img Magisk-v30.7.apk candidate
```

The last command runs offline on Linux x86-64 or arm64 using the APK's
statically linked `magiskboot`. On macOS or another host, use a Go booted
into Android with authorized root ADB. The stock shell cannot read
`/proc/cmdline`. Recovery sideload mode also lacks the required shell.
The patcher works in a new temporary folder under `/data/local/tmp` and
removes it on completion. It never flashes anything or changes the active slot.

```sh
adb devices
serial=YOUR_DEVICE_SERIAL
adb -s "$serial" root
adb -s "$serial" wait-for-device
python3 "$tool" original/boot.img Magisk-v30.7.apk candidate --adb "$serial"
```

The script checks the SHA-256 hashes of both inputs before running any
binaries. It uses the APK's own patcher with `LEGACYSAR=true` and
`RECOVERYMODE=false`. It selects `userdata` for pre-init storage based on
stock `fstab.pacific` (ext4 with file encryption), consistent with Magisk's
[selection logic](https://github.com/topjohnwu/Magisk/blob/v30.7/native/src/core/mount.rs).
It checks the repacked AVB1 signature with Magisk's tool. This is a new
signature from a public test key, so it requires an unlocked bootloader.
It also checks the v0 image checksum, unchanged command line and device
trees, exact kernel change, original ramdisk file contents, recovery init
backup and embedded Magisk payloads. The three Samsung-specific hex patches
in the upstream script can print `Failed to patch` on this Qualcomm kernel.
Only use output after the final `Verified` line.

The output includes `candidate/boot-magisk.img` and `candidate/magisk/`.
The latter always contains the ARM binaries for the Go, including the
32-bit companion, even on an x86-64 host. Keep the entire output local.

## Before testing

Only proceed on your own **already unlocked** Go with a working bootloader
recovery path. Unlocking wipes user data. Use a single connected device.
Save your own full boot and system partitions on a separate disk. For a
fresh stock Go, these Bash commands stop on a missing slot or a short read.

```bash
(
  set -euo pipefail
  adb root
  adb wait-for-device
  test "$(adb shell id -u | tr -d '\r')" = 0
  test "$(adb shell getprop ro.product.device | tr -d '\r')" = pacific
  test "$(adb shell getprop ro.build.version.incremental | tr -d '\r')" = 20480400000200000
  adb shell 'test -b /dev/block/bootdevice/by-name/userdata'
  adb shell 'grep " /data ext4 " /proc/mounts'
  slot=$(adb shell getprop ro.boot.slot_suffix | tr -d '\r')
  case "$slot" in _a|_b) ;; *) exit 1 ;; esac
  mkdir backup
  printf '%s\n' "$slot" > backup/slot
  for name in boot system; do
    part=/dev/block/bootdevice/by-name/$name$slot
    size=$(adb shell blockdev --getsize64 "$part" | tr -d '\r')
    adb exec-out "cat $part" > "backup/$name$slot.img"
    test "$(wc -c < "backup/$name$slot.img")" -eq "$size"
  done
  test "$(wc -c < candidate/boot-magisk.img)" -le "$(wc -c < "backup/boot$slot.img")"
  head -c 18993152 "backup/boot$slot.img" | cmp original/boot.img -
  hash=$(head -c 1932734464 "backup/system$slot.img" | shasum -a 256 | cut -d' ' -f1)
  test "$hash" = 544aac240a97b69bf65fed6a9cdbb3b40d5f663c56209e9086ed3c994408d37f
  grep -qw skip_initramfs < <(adb shell cat /proc/cmdline)
)
```

Stop on any error. Do not substitute a different slot, assume both slots
boot, or treat the smaller OTA file size as the boot partition capacity.

## First boot and recovery

The [Magisk daemon](https://github.com/topjohnwu/Magisk/blob/v30.7/native/src/core/bootstages.rs)
expects a working BusyBox and helpers. To stage them **once** on a fresh
headset, use the same root ADB session. This step writes to `/data` and
installs the full manager. Existing Magisk installs require separate handling.

```sh
adb install Magisk-v30.7.apk &&
adb shell 'mkdir -p /data/adb && chmod 700 /data/adb && mkdir /data/adb/magisk' &&
adb push candidate/magisk/. /data/adb/magisk/ &&
adb shell 'chown -R 0:0 /data/adb/magisk && chmod 755 /data/adb/magisk/*'
```

If staging fails, stop. If the bootloader supports a temporary boot, try
`fastboot boot candidate/boot-magisk.img` after entering the bootloader.
A rejected command is inconclusive. This helper never flashes a partition.
A temporary boot still has access to user data.

After Android starts, check `adb shell /sbin/magisk -V` for `30700` and
`adb shell ps | grep magiskd`. With root ADB, start the full manager with
`adb shell am start -n com.topjohnwu.magisk/.ui.MainActivity` and confirm
it shows the installed version. Run `adb unroot`, `adb wait-for-device`, then `adb shell id`
for uid 2000 before testing `adb shell su -c id`. Approve the manager
prompt on the headset only if desired. A hidden prompt can prevent this
test even with the daemon running. Root ADB alone proves nothing about
Magisk. A factory reset removes the staged environment. The stock kernel lacks `CONFIG_OVERLAY_FS`. A basic Magisk
module still worked in the test below.

A normal reboot ends a temporary boot. For a persistent install, first
verify a successful temporary boot, matching backups, the unlocked state
and current slot with `fastboot oem device-info` and `fastboot getvar current-slot`.
Flashing the wrong partition or a bad candidate can prevent startup.
On the test headset only, the slot reported `_b`, so the commands were
`fastboot flash boot_b candidate/boot-magisk.img` and `fastboot reboot`.
Leave the other slot and both system partitions alone. Check boot completion,
the slot and Magisk again after a normal restart.

If you need to revert, return to the bootloader with Volume Down and
Power. Compare `fastboot getvar current-slot` with `backup/slot` and
confirm which partition you changed. **Only restore that boot partition**
from your full backup. For example, if it was `boot_b`, use
`fastboot flash boot_b backup/boot_b.img`, then `fastboot reboot`.
This does not remove files or the manager from user data.

## Tests

From the project root run `python3 -B -m unittest discover -s scripts/magisk`.
Tests use synthetic boot images and mocked ADB calls.

The ADB build path also produced a 19,039,530-byte candidate on an unlocked
Go with a 64 MiB active boot partition. Magisk and OpenSSL verified its AVB1
signature. The checks compared the image with the official OTA and all ten
staged runtime files with the APK. On that Go, `fastboot boot` accepted the image on slot B.
Android completed startup with SELinux enforcing. The manager reported
30.7 (30700), Ramdisk Yes, Zygisk No. The daemon logged both post-fs-data
and service scripts and the corresponding directories existed. From root
ADB, `/sbin/su -c id` changed the SELinux context from `u:r:su:s0` to
`u:r:magisk:s0`. From the ordinary shell the manager opened
SuRequestActivity, but the prompt timed out, leaving a denial for the
shell. This is distinct from granting root to an app. Check the manager's
Superuser tab before retrying. No automatic grants were enabled.

The same image also survived multiple normal boots after flashing only
`boot_b`. Reading back the image prefix matched the candidate byte for
byte. The boot log included read-only `lsetxattr` warnings for files such
as `/sbin/adbd`. ADB, the daemon, the manager and VrApi remained usable.
This test used a single temporary module with `module.prop`, a
`system.prop` setting `debug.sf.show_pointer=1` and a plain text marker
under `system/etc/`. The property and marker appeared after reboot and a
virtual mouse had a visible cursor in a 2D app. Creating the module's
`remove` file and rebooting restored the property to zero, removed the
marker and left Magisk active. Third-party modules and firmware updates
remain untested.
