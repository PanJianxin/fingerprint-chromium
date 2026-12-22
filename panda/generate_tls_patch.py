#!/usr/bin/env python3
"""Generate the Panda patch against exact Chromium 148 source files."""
import argparse
import difflib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--source-root', type=Path, required=True)
args = parser.parse_args()
assert (ROOT / 'chromium_version.txt').read_text().strip() == '148.0.7778.215'
changes = []

def change(name, original, updated):
    changes.extend(difflib.unified_diff(original.splitlines(True), updated.splitlines(True),
        fromfile='a/' + name, tofile='b/' + name, n=3))

name = 'net/socket/ssl_client_socket_impl.cc'
original = (args.source_root / name).read_text()
# This patch is last in patches/series, after the upstream GREASE flag patch.
if '#include "base/command_line.h"' not in original:
    original = original.replace('#include "base/containers/span.h"',
        '#include "base/command_line.h"\n#include "base/containers/span.h"')
original = original.replace('SSL_CTX_set_grease_enabled(ssl_ctx_.get(), 1);',
    'int grease_mode = !base::CommandLine::ForCurrentProcess()->HasSwitch("disable-grease-tls");\n    SSL_CTX_set_grease_enabled(ssl_ctx_.get(), grease_mode);')
updated = original.replace('#include "net/socket/ssl_client_socket_impl.h"',
    '#include "net/socket/ssl_client_socket_impl.h"\n#include "net/ssl/panda_tls_config.h"')
keys = ['mode', 'grease', 'permute-extensions', 'alpn', 'supported-groups',
        'signature-algorithms', 'min-version', 'max-version', 'cipher-list', 'cipher-preference']
helper = '''
PandaTLSConfig ReadPandaTLSConfig() {
  PandaTLSConfig config;
  const auto* command = base::CommandLine::ForCurrentProcess();
  for (const char* key : {%s}) {
    const std::string flag = std::string("panda-tls-") + key;
    if (command->HasSwitch(flag)) config[key] = command->GetSwitchValueASCII(flag);
  }
  return config;
}
''' % ', '.join('"' + key + '"' for key in keys)
updated = updated.replace('namespace {\n', 'namespace {\n' + helper, 1)
updated = updated.replace('SSL_CTX_set_grease_enabled(ssl_ctx_.get(), grease_mode);',
    'SSL_CTX_set_grease_enabled(ssl_ctx_.get(),\n        PandaTLSGrease(ReadPandaTLSConfig(), grease_mode));')
needle = 'SSL_set_permute_extensions(ssl_.get(), 1);'
assert needle in updated
updated = updated.replace(needle, needle + '''
  if (!ApplyPandaTLSConfig(ssl_.get(), ReadPandaTLSConfig())) {
    LOG(ERROR) << "Invalid Panda TLS configuration";
    return ERR_INVALID_ARGUMENT;
  }''')
change(name, original, updated)

name = 'content/browser/service_host/utility_process_host.cc'
original = (args.source_root / name).read_text()
needle = 'static const char* const kSwitchNames[] = {'
assert original.count(needle) == 1
updated = original.replace(needle, needle + '\n' + '\n'.join(
    '      "panda-tls-' + key + '",' for key in keys))
change(name, original, updated)

name = 'net/BUILD.gn'
original = (args.source_root / name).read_text()
needle = '"socket/ssl_client_socket_impl.cc",'
assert original.count(needle) == 1
updated = original.replace(needle, needle + '\n    "ssl/panda_tls_config.h",')
change(name, original, updated)

header = (ROOT / 'panda/tls/panda_tls_config.h').read_text()
changes.extend(difflib.unified_diff([], header.splitlines(True),
    fromfile='/dev/null', tofile='b/net/ssl/panda_tls_config.h', n=3))
destination = ROOT / 'patches/extra/panda/001-tls-config-v1.patch'
destination.parent.mkdir(parents=True, exist_ok=True)
destination.write_text(''.join(changes))
print(destination.relative_to(ROOT))
