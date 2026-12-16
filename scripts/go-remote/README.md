# Original Oculus Go remote

The original remote uses an Oculus service. It doesn't have to show up as
a Linux mouse. This experimental utility asks the stock framework to report
status or pair a Go remote without the Horizon phone app. It doesn't modify
system files, unpair devices, copy bonding secrets or update firmware.
Pairing can change the saved remote association.

## Use

Use the unlocked Android 7.1.1 Go build `20480400000200000`, with Bluetooth
on and Android running. Put `adb`, JDK 17 and `d8` (Android Build Tools 34)
on PATH. Set `ANDROID_SERIAL` if multiple devices are attached.

```sh
adb root
adb wait-for-device
scripts/go-remote/run status
```

First wake the remote with its trigger. A factory reset may have restored
the original bond. If status is `CONNECTED`, try pointing and clicking
inside a VrApi app. If you need to pair, have only the intended Go remote
in pairing mode. Run

```sh
scripts/go-remote/run pair
```

Hold **Back + Oculus** together until the LED flashes. Keep the remote
close to the headset. The helper retries scan timeouts for about 30 seconds.
It stops on a service error, an ambiguous device list or an update state.
A successful pairing and a connected remote are separate checks. Run
`status` again and test the trigger in an app. A connection doesn't establish
that VR Shell, a specific browser page or a 2D app accepts the input.

If the service is unavailable, check `adb shell service list | grep -i remote`
and `adb shell id`. A permission error, null status or missing method needs
investigation on that build. Don't assume the remote is unpaired. Remove
the helper with `adb shell rm /data/local/tmp/go-remote.jar`. The normal
pairing record belongs to the framework.

## Evidence and tests

The [community pairing discussion](https://www.reddit.com/r/OculusGo/comments/1yf4kf4/is_there_any_hope_of_getting_these_working_again/)
points to the framework class. The stock `SystemUX` odex contains
`ControllerPairer.scanAndPair` calling `scanAndPairDevice(type, 500)`.
The matching boot class path exposes `com.oculus.os.Controllers` and
`getDeviceTypes()`. This helper uses reflection, reads the device type
from the service and runs via app_process. It ships no Oculus classes.
These methods are specific to the Go firmware.

Host tests use a fake service. On one unlocked Go the status command reported
type 0 and SEARCHING. The device log confirmed repeated 500 ms scans in
BleRemote. Keep the main Looper running while requesting device types.
Calling the service synchronously on the main thread timed out after 10 s.
A scan alone does not prove a successful bond or pointer delivery.

```sh
scripts/go-remote/run build
cd scripts/go-remote
javac --release 8 -d build GoRemote.java GoRemoteTest.java
java -cp build GoRemoteTest
```
