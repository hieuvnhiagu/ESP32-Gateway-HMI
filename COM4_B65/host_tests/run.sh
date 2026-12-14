#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
g++ -std=c++17 -Iinclude -Ihost_tests/stubs host_tests/web_test.cpp -o "$tmp/web_test" -lcrypto
"$tmp/web_test"
g++ -std=c++11 -Iinclude host_tests/sha_test.cpp -o "$tmp/sha_test" -lcrypto
"$tmp/sha_test"
python3 - "$tmp/page.js" <<'PY'
from pathlib import Path
import sys
s=Path('include/Web58Page.h').read_text();Path(sys.argv[1]).write_text(s.split('<script>',1)[1].split('</script>',1)[0])
PY
node --check "$tmp/page.js"
echo 'PASS: JavaScript syntax'
