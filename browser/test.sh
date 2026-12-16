#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
if [[ -n "${JAVA_HOME:-}" ]]; then export PATH="$JAVA_HOME/bin:$PATH"; fi
node --check probe/app.js
node --check probe/renderer.js
node --test probe.test.js
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
javac --release 8 -d "$temp" android/ProbeServer.java ProbeServerTest.java
java -cp "$temp" org.oculusgorevival.webxr.ProbeServerTest
