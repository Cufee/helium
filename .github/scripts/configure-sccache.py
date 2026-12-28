"""Make Chromium's generated build cacheable without dropping sanitizer flags."""

import re
import sys
from pathlib import Path

src = Path(sys.argv[1])
args = src / 'out/Default/args.gn'
config = src / 'build/config/sanitizers/BUILD.gn'

# Clang accepts both spellings. sccache rejects the separate -Xclang argument.
text = config.read_text()
joined = re.sub(r'"-Xclang",\s*"-falloc-token-mode=', '"-Xclang=-falloc-token-mode=', text)
if joined != text:
    config.write_text(joined)

# sccache cannot track Clang header modules. Use the same libc++ via headers.
original = args.read_text()
flags = re.sub(r'^symbol_level=.*$', 'symbol_level=0', original, flags=re.M)
flags = re.sub(r'^use_clang_modules\s*=.*\n?', '', flags, flags=re.M)
flags = flags.rstrip() + '\nuse_clang_modules=false\n'
if flags != original:
    args.write_text(flags)
