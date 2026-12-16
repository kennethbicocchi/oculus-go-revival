#!/bin/sh
# Run only in prepare.py's disposable workspace. Magisk chmods the whole tree.
[ -f stock.img ] && [ -f boot_patch.sh ] && [ -x magiskboot ] || exit 1

# The sourced path skips Android app detection. Supply its two callbacks.
ui_print() { printf '%s\n' "$*"; }
abort() { printf '%s\n' "$*" >&2; exit 1; }
SOURCEDMODE=true
BOOTMODE=true
LEGACYSAR=true
RECOVERYMODE=false
KEEPVERITY=true
KEEPFORCEENCRYPT=true
PATCHVBMETAFLAG=false
# Stock fstab.pacific uses ext4, file-based encryption and the userdata GPT
# label. Never run the target's magisk --preinit-device against the host.
PREINITDEVICE=userdata
set -- stock.img
. ./boot_patch.sh || exit 1
./magiskboot verify new-boot.img || abort "Invalid or absent AVB1 signature"
