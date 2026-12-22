#!/usr/bin/env python3
"""Stage a fully built local TLS core without changing installed applications."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def fileDigest(file):
    digest = hashlib.sha256()
    with file.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    build = args.build_dir.resolve()
    source = build.parent.parent
    state = json.loads((source / 'panda-build-state.json').read_text())
    if not state.get('fullChromiumBuilt'):
        parser.error('Full Chromium build has not completed')
    if state['tlsPatchSha256'] != fileDigest(ROOT / 'patches/extra/panda/001-tls-config-v1.patch'):
        parser.error('Built TLS patch differs from current source')
    if state.get('surfacePatchSha256') != fileDigest(ROOT / 'patches/extra/panda/005-coherent-surface-fingerprints.patch'):
        parser.error('Built surface fingerprint patch differs from current source')
    if state.get('uaPatchSha256') != fileDigest(ROOT / 'patches/extra/panda/004-user-agent-client-hints.patch'):
        parser.error('Built fingerprint patch differs from current source')
    nativeSpace = state.get('nativeSpaceConfigVersion') == 1
    if nativeSpace:
        nativePatches = [ROOT / 'patches' / line.strip()
                         for line in (ROOT / 'patches/series').read_text().splitlines()
                         if line.startswith('extra/panda/') and int(Path(line).name[:3]) >= 6]
        if set(state.get('nativePatchSha256', {})) != {patch.name for patch in nativePatches}:
            parser.error('Native build does not record the complete current patch series')
        for patch in nativePatches:
            name = patch.name
            if state.get('nativePatchSha256', {}).get(name) != fileDigest(patch):
                parser.error('Built native Space patch differs from current source: ' + name)
        headers = state.get('nativeHeaderSha256', {})
        if not headers:
            parser.error('Native Space build lacks canonical header hashes')
        for name, digest in headers.items():
            if fileDigest(ROOT / 'panda/space' / name) != digest:
                parser.error('Built native Space header differs from current source: ' + name)
    output = args.output.resolve()
    if output.exists():
        parser.error('Output exists; preserve the existing artifact')
    app = build / 'Chromium.app'
    with (app / 'Contents/Info.plist').open('rb') as stream:
        version = plistlib.load(stream)['CFBundleShortVersionString']
    if version != '148.0.7778.215':
        parser.error('Unexpected built Chromium version: ' + version)
    stage = Path(tempfile.mkdtemp(prefix='tls-package-', dir=source.parent))
    stagedApp = stage / 'Chromium.app'
    subprocess.run(['ditto', str(app), str(stagedApp)], check=True)
    subprocess.run(['codesign', '--force', '--deep', '--sign', '-',
                    '--preserve-metadata=entitlements', str(stagedApp)], check=True)
    subprocess.run(['codesign', '--verify', '--deep', '--strict', str(stagedApp)], check=True)
    executable = stagedApp / 'Contents/MacOS/Chromium'
    command = [sys.executable, str(ROOT / 'panda/write_tls_manifest.py'),
               '--executable', str(executable), '--chromium-version', version, '--fingerprint-config-version', '2']
    if nativeSpace:
        command += ['--native-space-config-version', '1']
    subprocess.run(command, check=True)
    subprocess.run(['codesign', '--verify', '--deep', '--strict', str(stagedApp)], check=True)
    manifest = json.loads((stage / 'Chromium.app.panda-tls.json').read_text())
    assert manifest['executableSha256'] == fileDigest(executable)
    assert manifest['engineSha256'] == fileDigest(stagedApp / 'Contents/Frameworks/Chromium Framework.framework/Chromium Framework')
    shutil.copyfile(source / 'LICENSE', stage / 'LICENSE.chromium')
    shutil.copyfile(ROOT / 'LICENSE', stage / 'LICENSE.panda-fork')
    receipt = {**state, 'packagedTime': datetime.now(timezone.utc).isoformat(),
               'upstreamCommit': '13b89eae304123f0710f2d33fd0816a2f61d7ffc',
               'signing': 'ad-hoc development', 'capability': manifest,
               'serverHandshakeVerified': False, 'fingerprintVerified': False,
               'nativeSpaceVerified': False}
    (stage / 'build-receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    output.parent.mkdir(parents=True, exist_ok=True)
    shutil.move(str(stage), str(output))
    print(output)


if __name__ == '__main__':
    main()
