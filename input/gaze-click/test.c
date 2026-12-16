#include "policy.h"
#include <assert.h>

static bool check(const char *text) {
    FILE *file = tmpfile();
    assert(file);
    assert(fputs(text, file) >= 0);
    rewind(file);
    bool ok = shell_focused(file);
    fclose(file);
    return ok;
}

int main(void) {
    const char *valid = "  mCurrentFocus=Window{6f2715e u0 com.oculus.vrshell/com.oculus.vrshell.MainActivity}\n";
    assert(check(valid));
    assert(check("other line\nmCurrentFocus=Window{abc u0 com.oculus.vrshell/com.oculus.vrshell.MainActivity}\n"));
    assert(!check("mCurrentFocus=null\n"));
    assert(!check("mCurrentFocus=Window{1 u0 com.oculus.vrshell/.MainActivity}\n"));
    assert(!check("mCurrentFocus=Window{1 u0 com.oculus.vrshell/com.oculus.vrshell.OtherActivity}\n"));
    assert(!check("mCurrentFocus=Window{1 u1 com.oculus.vrshell/com.oculus.vrshell.MainActivity}\n"));
    assert(!check("mCurrentFocus=Window{1 u0 com.oculus.vrshell/com.oculus.vrshell.MainActivity EXITING}\n"));
    assert(!check("mCurrentFocus=Window{1 u0 com.oculus.vrshell/com.oculus.vrshell.MainActivity}\nmCurrentFocus=null\n"));
    bool held = true;
    assert(!new_press(&held, 1));
    assert(!new_press(&held, 2));
    assert(!new_press(&held, 0));
    assert(new_press(&held, 1));
    assert(!new_press(&held, 1));
    assert(!new_press(&held, 2));
    assert(!new_press(&held, 0));
    assert(new_press(&held, 1));
    puts("VR Shell focus and volume button tests passed.");
}
