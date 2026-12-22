#!/usr/bin/env python3
"""Stage a freshly built Windows kernel for runtime acceptance, without installing it."""
import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

from build_macos import ROOT, VERSION, MANAGED_TMP, fileDigest


def verifyPe(file):
    with file.open('rb') as stream:
        if stream.read(2) != b'MZ':
            raise ValueError('Not a Windows executable: ' + file.name)
        stream.seek(0x3c)
        offset = struct.unpack('<I', stream.read(4))[0]
        stream.seek(offset)
        if stream.read(4) != b'PE\0\0' or stream.read(2) != b'\x64\x86':
            raise ValueError('Not Windows x64: ' + file.name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    build, output = args.build_dir.resolve(), args.output.resolve()
    source = build.parent.parent
    if not build.is_relative_to(MANAGED_TMP) or not output.is_relative_to(MANAGED_TMP):
        parser.error('Build and pre-acceptance package must remain in managed scratch')
    if output.exists():
        parser.error('Output already exists')
    state = json.loads((source / 'panda-windows-build-state.json').read_text())
    if (not state.get('fullChromiumBuilt') or state.get('target') != 'windows-x64'
            or state.get('chromiumVersion') != VERSION):
        parser.error('Full Windows x64 Chromium build has not completed')
    patches = {file.name: fileDigest(file)
               for file in sorted((ROOT / 'patches/extra/panda').glob('*.patch'))}
    if state.get('patchSha256') != patches:
        parser.error('Built patch series differs from current source')
    if state.get('windowsGeneratedOutputLockSha256') != fileDigest(ROOT / 'panda/windows-generated-output.lock.json'):
        parser.error('Windows generated resource inputs changed after compilation')
    if fileDigest(build / 'args.gn') != state['buildArgsSha256']:
        parser.error('Build arguments changed after compilation')
    buildArgs = (build / 'args.gn').read_text()
    for key in ('is_debug', 'dcheck_always_on'):
        values = re.findall(r'^\s*' + key + r'\s*=\s*(true|false)\s*(?:#.*)?$',
                            buildArgs, re.MULTILINE)
        if not values or values[-1] != 'false':
            parser.error('Windows release requires ' + key + ' = false')
    for name, field in [('chrome.exe', 'executableSha256'), ('chrome.dll', 'engineSha256')]:
        verifyPe(build / name)
        if fileDigest(build / name) != state.get(field):
            parser.error('Build binary changed: ' + name)
    # //chrome:chrome is a group on Windows; GN writes group dependencies
    # beside its stamp instead of beside the final reordered executable.
    deps = build / 'obj/chrome/chrome.runtime_deps'
    if not deps.is_file():
        parser.error('Generate the chrome runtime dependency list before packaging')
    files = []
    excluded = 0
    for line in deps.read_text().splitlines():
        relative = Path(line)
        file = (build / relative).resolve()
        if relative.is_absolute() or not file.is_relative_to(build):
            parser.error('Runtime dependency escapes the build directory: ' + line)
        if file.is_file():
            files.append((file, relative))
        elif file.is_dir():
            files.extend((child, child.relative_to(build))
                         for child in file.rglob('*') if child.is_file())
        else:
            parser.error('Runtime dependency is missing: ' + line)
    # GN also lists intermediate DevTools sources, unreordered executables and
    # debugging symbols. Release resources are already in resources.pak. These
    # build-only paths are absent from Chromium's chrome.release manifest and
    # can exceed Windows Explorer/PowerShell's extraction path limit.
    runtimeFiles = []
    for file, relative in files:
        if relative.parts[0] in ('gen', 'initialexe') or relative.suffix == '.pdb':
            excluded += 1
        else:
            runtimeFiles.append((file, relative))
    files = runtimeFiles
    if not all(any(relative == Path(name) for _, relative in files)
               for name in ('chrome.exe', 'chrome.dll', 'resources.pak', 'icudtl.dat')):
        parser.error('Chromium runtime dependency list is incomplete')
    output.mkdir(parents=True)
    for file, relative in files:
        target = output / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(file, target)
    subprocess.run([sys.executable, str(ROOT / 'panda/write_tls_manifest.py'),
                    '--executable', str(output / 'chrome.exe'),
                    '--chromium-version', VERSION, '--fingerprint-config-version', '2',
                    '--native-space-config-version', '1'], check=True)
    capability = json.loads((output / 'chrome.exe.panda-tls.json').read_text())
    shutil.copy2(source / 'LICENSE', output / 'LICENSE.chromium')
    shutil.copy2(ROOT / 'LICENSE', output / 'LICENSE.panda-fork')
    shutil.copy2(build / 'args.gn', output / 'build-args.gn')
    receipt = dict(state, packagedTime=datetime.now(timezone.utc).isoformat(),
                   upstreamCommit='13b89eae304123f0710f2d33fd0816a2f61d7ffc',
                   signing='unsigned local development build', capability=capability,
                   buildConfiguration=dict(isDebug=False, dcheckAlwaysOn=False),
                   runtimeDependencyListSha256=fileDigest(deps),
                   excludedBuildOnlyFiles=excluded,
                   serverHandshakeVerified=False, fingerprintVerified=False,
                   nativeSpaceVerified=False)
    (output / 'build-receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print(output)


if __name__ == '__main__':
    main()
