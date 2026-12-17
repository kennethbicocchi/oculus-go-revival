#pragma once
#include <sys/system_properties.h>
#include <stdio.h>
#include <string.h>
#include "VrApi.h"

// Debug-only submission telemetry. One log line per 60 successful stereo
// frames. The timestamps are returns from SubmitFrame2, not display fences.
namespace pacific {
struct Pacing {
    int requested, total, used;
    int64_t last;
    char intervals[960];

    void start(ovrMobile *vr, HxConfig *config) {
        *this = {};
        char value[PROP_VALUE_MAX] = {};
        __system_property_get("debug.go.hz", value);
        if (strcmp(value, "60") && strcmp(value, "72")) return;
        requested = atoi(value);
        int result = vrapi_SetDisplayRefreshRate(vr, float(requested));
        if (result >= 0 && config) config->refreshHz = float(requested);
        __android_log_print(ANDROID_LOG_INFO, "GoPace", "request=%d result=%d", requested, result);
    }

    void record(const ovrJava &java) {
        if (!requested) return;
        int64_t now = hxp::nowNs();
        if (last) {
            int n = snprintf(intervals + used, sizeof(intervals) - used, "%s%lld",
                used ? "," : "", (long long)((now - last + 500) / 1000));
            if (n > 0 && (size_t)n < sizeof(intervals) - used) used += n;
        }
        last = now;
        if (++total % 60 != 1 || total == 1) return;
        __android_log_print(ANDROID_LOG_INFO, "GoPace",
            "n=%d ns=%lld hz=%.2f fps=%.2f stale=%.2f early=%.2f tears=%.2f throttled=%d us=%s",
            total, (long long)now,
            vrapi_GetSystemPropertyFloat(&java, VRAPI_SYS_PROP_DISPLAY_REFRESH_RATE),
            vrapi_GetSystemStatusFloat(&java, VRAPI_SYS_STATUS_APP_FRAMES_PER_SECOND),
            vrapi_GetSystemStatusFloat(&java, VRAPI_SYS_STATUS_STALE_FRAMES_PER_SECOND),
            vrapi_GetSystemStatusFloat(&java, VRAPI_SYS_STATUS_EARLY_FRAMES_PER_SECOND),
            vrapi_GetSystemStatusFloat(&java, VRAPI_SYS_STATUS_SCREEN_TEARS_PER_SECOND),
            vrapi_GetSystemStatusInt(&java, VRAPI_SYS_STATUS_THROTTLED), intervals);
        used = 0;
    }
};
} // namespace pacific
