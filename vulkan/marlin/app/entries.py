"""Emit the exact pass-through entry points imported by the ARM64 sample.

The NDK header is used only to obtain spelling and types. The client
library must be hash-checked independently by the sample packager.
"""
from pathlib import Path
import re
import sys

header = Path(sys.argv[1]).read_text()
skipped = {'vkEnumerateInstanceExtensionProperties', 'vkGetInstanceProcAddr'}
for fn in Path(__file__).with_name('client.txt').read_text().splitlines():
    if fn in skipped:
        continue
    m = re.search(r'VKAPI_ATTR\s+(\w+)\s+VKAPI_CALL\s+' + re.escape(fn) + r'\(([^;]*)\);', header)
    if not m:
        raise SystemExit('Missing NDK declaration: ' + fn)
    returns, args = m.groups()
    args = ' '.join(args.split())
    names = [s.split()[-1] for s in args.split(',')]
    if any(not name.isidentifier() for name in names):
        raise SystemExit('Unsupported signature: ' + args)
    is_instance = args.startswith(('VkInstance ', 'VkPhysicalDevice '))
    prefix = 'return ' if returns != 'void' else ''
    dispatch = 'instance_fn' if is_instance else 'device_fn'
    print('VKAPI_ATTR %s VKAPI_CALL %s(%s) {' % (returns, fn, args))
    print('    %s((PFN_%s)%s("%s"))(%s);' % (prefix, fn, dispatch, fn, ', '.join(names)))
    print('}')
