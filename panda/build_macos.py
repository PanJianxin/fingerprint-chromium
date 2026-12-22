#!/usr/bin/env python3
"""Prepare pinned macOS ARM64 tools, then compile an already patched 148 tree."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import shutil
import subprocess
import sys
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
VERSION = '148.0.7778.215'
MANAGED_TMP = Path.home() / 'Workspaces/.workspace/tmp'
CLANG_BUCKET = 'https://commondatastorage.googleapis.com/chromium-browser-clang'


def run(command, source, environment, **kwargs):
    print('+ ' + ' '.join(map(str, command)), flush=True)
    return subprocess.run(list(map(str, command)), cwd=source, env=environment,
                          check=True, **kwargs)


def fileDigest(file):
    digest = hashlib.sha256()
    with file.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def fetchArchive(bucket, item, cache, destination):
    archive = cache / item['sha256sum']
    if not archive.exists() or fileDigest(archive) != item['sha256sum']:
        partial = archive.with_suffix('.partial')
        url = f"https://commondatastorage.googleapis.com/{bucket}/{item['object_name']}"
        print('Downloading ' + url, flush=True)
        with urllib.request.urlopen(url, timeout=120) as response, partial.open('wb') as output:
            while chunk := response.read(1024 * 1024):
                output.write(chunk)
        if partial.stat().st_size != item['size_bytes'] or fileDigest(partial) != item['sha256sum']:
            raise RuntimeError('Pinned dependency digest mismatch: ' + item['object_name'])
        partial.replace(archive)
    stamp = destination / '.panda-package-sha256'
    if stamp.exists() and stamp.read_text().strip() == item['sha256sum']:
        return
    destination.mkdir(parents=True, exist_ok=True)
    if tarfile.is_tarfile(archive):
        with tarfile.open(archive) as package:
            package.extractall(destination, filter='data')
    else:
        target = destination / item['output_file']
        if not target.resolve().is_relative_to(destination.resolve()):
            raise RuntimeError('Dependency output escapes its directory')
        shutil.copyfile(archive, target)
        target.chmod(0o755)
    stamp.write_text(item['sha256sum'] + '\n')


def prepareTools(source, cache, environment):
    # Use Chromium's own DEPS parser rather than evaluating arbitrary Python.
    sys.path.insert(0, str(source / 'third_party/depot_tools'))
    import gclient_eval
    deps = gclient_eval.Exec((source / 'DEPS').read_text(), filename='DEPS',
                            builtin_vars={'host_os': 'mac', 'host_cpu': 'arm64'})
    for name in ('src/third_party/node/mac_arm64', 'src/buildtools/mac_arm64-format'):
        entry = deps['deps'][name]
        for item in entry['objects']:
            fetchArchive(entry['bucket'], item, cache, source / name.removeprefix('src/'))
    for script in ('tools/clang/scripts/update.py', 'tools/rust/update_rust.py'):
        run([sys.executable, source / script], source, environment)
    run([sys.executable, source / 'tools/clang/scripts/update.py', '--package', 'objdump'], source, environment)
    cipd = source / 'third_party/depot_tools/cipd'
    devtoolsDeps = gclient_eval.Exec((source / 'third_party/devtools-frontend/src/DEPS').read_text(), filename='DevTools DEPS')
    packages = [(name, deps['deps'][name]) for name in ('src/buildtools/mac', 'src/third_party/ninja')]
    packages.append(('src/third_party/devtools-frontend/src/third_party/esbuild', devtoolsDeps['deps']['third_party/esbuild']))
    for name, entry in packages:
        ensure = '$ParanoidMode CheckIntegrity\n' + '\n'.join(
            item['package'].replace('${{arch}}', 'arm64').replace('${{platform}}', 'mac-arm64') + ' ' + item['version']
            for item in entry['packages']) + '\n'
        run([cipd, 'ensure', '-root', source / name.removeprefix('src/'),
             '-cache-dir', cache / 'cipd', '-ensure-file', '-'], source, environment,
            input=ensure, text=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, required=True)
    parser.add_argument('--cache-dir', type=Path, required=True)
    parser.add_argument('--prepare-only', action='store_true')
    parser.add_argument('--developer-dir', type=Path)
    parser.add_argument('--sdk', type=Path, help='Explicit compatible macOS SDK bundle')
    parser.add_argument('--jobs', type=int, default=12)
    args = parser.parse_args()
    if sys.version_info < (3, 12):
        parser.error('Use Python 3.12 or later for safe dependency extraction')
    if platform.system() != 'Darwin' or platform.machine() != 'arm64':
        parser.error('This builder targets a native macOS ARM64 host')
    source, cache = args.source_root.resolve(), args.cache_dir.resolve()
    if not source.is_relative_to(MANAGED_TMP) or not cache.is_relative_to(MANAGED_TMP):
        parser.error('Source and dependency cache must be in managed workspace scratch')
    version = dict(line.split('=', 1) for line in (source / 'chrome/VERSION').read_text().splitlines())
    if '.'.join(version[key] for key in ('MAJOR', 'MINOR', 'BUILD', 'PATCH')) != VERSION:
        parser.error('Expected the exact Chromium ' + VERSION + ' source')
    header = source / 'net/ssl/panda_tls_config.h'
    if not header.exists() or header.read_bytes() != (ROOT / 'panda/tls/panda_tls_config.h').read_bytes():
        parser.error('Apply the full Panda patch series before building')
    surface = source / 'third_party/blink/renderer/platform/graphics/panda_surface_noise.h'
    if not surface.exists() or surface.read_bytes() != (ROOT / 'panda/fingerprint/panda_surface_noise.h').read_bytes():
        parser.error('Apply the coherent surface fingerprint patch before building')
    nativeHeaders = {}
    for canonical in sorted((ROOT / 'panda/space').glob('*.h')):
        directory = 'chrome/browser/ui/views/frame'
        if canonical.name == 'panda_native_control.h':
            directory = 'chrome/browser'
        elif canonical.name == 'panda_space_config.h':
            directory = 'content/public/browser'
        patched = source / directory / canonical.name
        if not patched.is_file() or patched.read_bytes() != canonical.read_bytes():
            parser.error('Apply the full native Space patch series before building: ' + canonical.name)
        nativeHeaders[canonical.name] = fileDigest(patched)
    nativePatches = [ROOT / 'patches' / line.strip()
                     for line in (ROOT / 'patches/series').read_text().splitlines()
                     if line.startswith('extra/panda/') and int(Path(line).name[:3]) >= 6]
    if not 1 <= args.jobs <= 32:
        parser.error('--jobs must be between 1 and 32')
    cache.mkdir(parents=True, exist_ok=True)
    environment = dict(os.environ)
    environment['TMPDIR'] = str(cache)
    # Domain substitution deliberately disables build-script Google URLs. Use
    # the documented override only for fetching the pinned compiler packages.
    environment['CDS_CLANG_BUCKET_OVERRIDE'] = CLANG_BUCKET
    environment['DEPOT_TOOLS_UPDATE'] = '0'
    environment['PATH'] = str(Path(sys.executable).parent) + os.pathsep + environment.get('PATH', '')
    if args.developer_dir:
        environment['DEVELOPER_DIR'] = str(args.developer_dir.resolve())
    prepareTools(source, cache, environment)
    report = {'preparedTime': datetime.now(timezone.utc).isoformat(), 'chromiumVersion': VERSION,
              'tlsPatchSha256': fileDigest(ROOT / 'patches/extra/panda/001-tls-config-v1.patch'),
              'uaPatchSha256': fileDigest(ROOT / 'patches/extra/panda/004-user-agent-client-hints.patch'),
              'surfacePatchSha256': fileDigest(ROOT / 'patches/extra/panda/005-coherent-surface-fingerprints.patch'),
              'nativeSpaceConfigVersion': 1, 'nativeHeaderSha256': nativeHeaders,
              'nativePatchSha256': {patch.name: fileDigest(patch) for patch in nativePatches},
              'toolchainPrepared': True, 'fullChromiumBuilt': False, 'stage': 'prepared', 'jobs': args.jobs}
    reportPath = source / 'panda-build-state.json'
    reportPath.write_text(json.dumps(report, indent=2) + '\n')
    if args.prepare_only:
        return
    try:
        run(['xcodebuild', '-version'], source, environment)
        run(['xcrun', '--sdk', 'macosx', '--show-sdk-version'], source, environment)
    except subprocess.CalledProcessError:
        raise SystemExit('Full Xcode is unavailable. Install/open Xcode, or pass --developer-dir Xcode.app/Contents/Developer. No kernel was replaced.')
    metalProbe = subprocess.run(['xcrun', 'metal', '--version'], cwd=source, env=environment,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if metalProbe.returncode:
        run(['xcodebuild', '-downloadComponent', 'MetalToolchain'], source, environment)
    run(['xcrun', 'metal', '--version'], source, environment)
    output = source / 'out/PandaTLS148'
    output.mkdir(parents=True, exist_ok=True)
    flags = (ROOT / 'flags.gn').read_text() + '\n' + (ROOT / 'panda/macos.args.gn').read_text()
    if args.sdk:
        if not (args.sdk / 'SDKSettings.plist').is_file():
            parser.error('--sdk must point to a complete macOS SDK bundle')
        with (args.sdk / 'SDKSettings.plist').open('rb') as stream:
            sdkVersion = str(plistlib.load(stream)['Version'])
        print('Using explicit SDK ' + sdkVersion + ': ' + str(args.sdk.resolve()), flush=True)
        report['sdkVersion'] = sdkVersion
        report['sdkPath'] = str(args.sdk.resolve())
        reportPath.write_text(json.dumps(report, indent=2) + '\n')
        flags += '\nmac_sdk_path = ' + json.dumps(str(args.sdk.resolve())) + '\n'
    (output / 'args.gn').write_text(flags)
    gn = source / 'buildtools/mac/gn'
    run([gn, 'gen', output, '--fail-on-unused-args'], source, environment)
    report['stage'] = 'building'
    report['buildArgsSha256'] = fileDigest(output / 'args.gn')
    reportPath.write_text(json.dumps(report, indent=2) + '\n')
    run([source / 'third_party/ninja/ninja', '-C', output, '-j', args.jobs, 'chrome'], source, environment)
    executable = output / 'Chromium.app/Contents/MacOS/Chromium'
    if not executable.is_file():
        raise SystemExit('Ninja returned without the expected Chromium executable')
    report['fullChromiumBuilt'] = True
    report['stage'] = 'built'
    report['builtTime'] = datetime.now(timezone.utc).isoformat()
    reportPath.write_text(json.dumps(report, indent=2) + '\n')
    print(executable)


if __name__ == '__main__':
    main()
