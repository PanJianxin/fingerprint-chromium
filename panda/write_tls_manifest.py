#!/usr/bin/env python3
"""Bind declared TLS v1 capability to a newly built, signed executable."""
import argparse
import hashlib
import json
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('--executable', type=Path, required=True)
parser.add_argument('--chromium-version', choices=['148.0.7778.215'], required=True)
parser.add_argument('--fingerprint-config-version', type=int, choices=[1, 2])
parser.add_argument('--native-space-config-version', type=int, choices=[1])
args = parser.parse_args()
def fileDigest(file):
    digest = hashlib.sha256()
    with file.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


digest = fileDigest(args.executable)
engine = args.executable
if engine.parent.name == 'MacOS' and engine.parent.parent.name == 'Contents':
    engine = engine.parent.parent / 'Frameworks/Chromium Framework.framework/Chromium Framework'
elif engine.name == 'chrome.exe':
    engine = engine.parent / 'chrome.dll'
engineDigest = fileDigest(engine)
result = {'tlsConfigVersion': 1, 'chromiumVersion': args.chromium_version,
          'executableSha256': digest, 'engineSha256': engineDigest}
if args.fingerprint_config_version:
    result['fingerprintConfigVersion'] = args.fingerprint_config_version
if args.native_space_config_version:
    result['nativeSpaceConfigVersion'] = args.native_space_config_version
if args.executable.parent.name == 'MacOS' and args.executable.parent.parent.name == 'Contents':
    # Contents/MacOS is reserved for nested signed code. A JSON sidecar there
    # breaks Apple's resource seal and cannot be signed as executable code.
    bundle = args.executable.parent.parent.parent
    output = bundle.with_name(bundle.name + '.panda-tls.json')
else:
    output = Path(str(args.executable) + '.panda-tls.json')
output.write_text(json.dumps(result, indent=2) + '\n')
print(output)
