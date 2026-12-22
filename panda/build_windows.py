#!/usr/bin/env python3
"""Cross-build the patched Chromium 148 Windows x64 kernel on macOS ARM64.

Microsoft's SDK is packaged on Windows with Chromium's unmodified
depot_tools/win_toolchain/package_from_installed.py. It is a build input only;
do not redistribute the SDK inside the browser product.
"""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import sys
import tarfile
import urllib.request

from build_macos import (CLANG_BUCKET, MANAGED_TMP, ROOT, VERSION, fetchArchive,
                         fileDigest, prepareTools, run)


def prepareWindowsGeneratedOutputs(source, cache):
    # The ungoogled "lite" source archive prunes checked-in binary MIDL/MC
    # outputs. A non-Windows host cannot run Microsoft's generators. Restore
    # only the exact upstream files, pinned individually to this source tag.
    lockPath = ROOT / 'panda/windows-generated-output.lock.json'
    lock = json.loads(lockPath.read_text())
    if lock['chromiumVersion'] != VERSION:
        raise RuntimeError('Windows generated resources use a different baseline')
    for relative, entry in lock['files'].items():
        path = Path(relative)
        allowed = (relative.startswith('third_party/win_build_output/') or relative in (
            'chrome/app/etw_events/MSG00001.bin', 'chrome/app/etw_events/chrome_events_winTEMP.BIN'))
        if path.is_absolute() or '..' in path.parts or not allowed:
            raise RuntimeError('Invalid Windows generated resource path')
        target = source / path
        if target.is_file() and fileDigest(target) == entry['sha256']:
            continue
        archive = cache / 'windows-generated' / path
        archive.parent.mkdir(parents=True, exist_ok=True)
        if not archive.is_file() or fileDigest(archive) != entry['sha256']:
            partial = archive.with_suffix(archive.suffix + '.partial')
            with urllib.request.urlopen(lock['sourceBaseUrl'] + relative, timeout=60) as response, partial.open('wb') as stream:
                shutil.copyfileobj(response, stream)
            if partial.stat().st_size != entry['sizeBytes'] or fileDigest(partial) != entry['sha256']:
                raise RuntimeError('Windows generated resource digest mismatch: ' + relative)
            partial.replace(archive)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, target)
    # An incremental build may have copied the MC directory before the pruned
    # binary was restored. Its declared outputs cover .h/.rc, not the .bin.
    # Invalidate an incomplete copy so Chromium's own action runs again.
    prefix = 'third_party/win_build_output/mc/'
    for relative, entry in lock['files'].items():
        if not relative.startswith(prefix):
            continue
        generated = source / 'out/PandaWindows148/gen' / relative.removeprefix(prefix)
        if not generated.is_file() or fileDigest(generated) != entry['sha256']:
            if generated.parent.is_dir():
                for resource in generated.parent.glob('*.rc'):
                    resource.unlink()
    return fileDigest(lockPath)


def prepareWindowsTools(source, cache, environment):
    prepareTools(source, cache, environment)
    import gclient_eval
    deps = gclient_eval.Exec((source / 'DEPS').read_text(), filename='DEPS',
                            builtin_vars={'host_os': 'mac', 'host_cpu': 'arm64'})
    # The macOS source download omitted Windows-only git dependencies. Fetch
    # their exact DEPS commits, retaining each repository's license and layout.
    for name in ('microsoft_dxheaders', 'microsoft_webauthn', 'openxr'):
        key = 'src/third_party/' + name + '/src'
        entry = deps['deps'][key]
        repository, revision = entry['url'].split('/external/github.com/', 1)[1].rsplit('@', 1)
        repository = repository.removesuffix('.git')
        if not re.fullmatch(r'[0-9a-f]{40}', revision):
            raise RuntimeError('Windows dependency is not commit-pinned: ' + name)
        target = source / key.removeprefix('src/')
        stamp = target / '.panda-dependency.json'
        if stamp.is_file() and json.loads(stamp.read_text()).get('commit') == revision:
            continue
        archive = cache / (name + '-' + revision + '.tar.gz')
        if not archive.is_file():
            print('Downloading pinned Windows dependency: ' + repository + '@' + revision, flush=True)
            request = urllib.request.Request('https://codeload.github.com/' + repository + '/tar.gz/' + revision,
                                             headers={'User-Agent': 'PandaBrowser-kernel-build'})
            with urllib.request.urlopen(request, timeout=120) as response, archive.open('wb') as stream:
                shutil.copyfileobj(response, stream)
        extracted = cache / (name + '-' + revision)
        extracted.mkdir(exist_ok=True)
        with tarfile.open(archive) as package:
            package.extractall(extracted, filter='data')
        roots = [item for item in extracted.iterdir() if item.is_dir()]
        if len(roots) != 1:
            raise RuntimeError('Unexpected Windows dependency archive layout: ' + name)
        shutil.copytree(roots[0], target, dirs_exist_ok=True)
        stamp.write_text(json.dumps(dict(repository=repository, commit=revision,
                                         archiveSha256=fileDigest(archive)), indent=2) + '\n')
    clang = deps['deps']['src/third_party/llvm-build/Release+Asserts']
    runtime = next(item for item in clang['objects']
                   if '/clang-win-runtime-library-' in item['object_name'])
    fetchArchive(clang['bucket'], runtime, cache,
                 source / 'third_party/llvm-build/Release+Asserts')

    # Keep the macOS compiler binaries. Only add the matching Windows standard
    # library from the exact same pinned Chromium Rust toolchain archive.
    rust = deps['deps']['src/third_party/rust-toolchain']
    windowsRust = next(item for item in rust['objects']
                       if item['object_name'].startswith('Win/'))
    rustStage = cache / 'windows-rust'
    fetchArchive(rust['bucket'], windowsRust, cache, rustStage)
    triple = 'x86_64-pc-windows-msvc'
    rustLib = rustStage / 'lib/rustlib' / triple
    if not rustLib.is_dir():
        raise RuntimeError('Pinned Rust archive is missing the Windows x64 target')
    shutil.copytree(rustLib, source / 'third_party/rust-toolchain/lib/rustlib' / triple,
                    dirs_exist_ok=True)

    rc = source / 'build/toolchain/win/rc/mac/rc'
    rcHash = rc.with_suffix('.sha1').read_text().strip()
    if not rc.exists() or hashlib.sha1(rc.read_bytes()).hexdigest() != rcHash:
        with urllib.request.urlopen(
                CLANG_BUCKET + '/rc/' + rcHash, timeout=120) as response:
            content = response.read()
        if hashlib.sha1(content).hexdigest() != rcHash:
            raise RuntimeError('Chromium resource compiler digest mismatch')
        rc.write_bytes(content)
        rc.chmod(0o755)
    # Windows packaging runs the host 7z, not a Windows executable under Wine.
    name = 'src/third_party/lzma_sdk/bin/host_platform'
    entry = deps['deps'][name]
    ensure = '$ParanoidMode CheckIntegrity\n' + '\n'.join(
        item['package'].replace('${platform}', 'mac-arm64') + ' ' + item['version']
        for item in entry['packages']) + '\n'
    run([source / 'third_party/depot_tools/cipd', 'ensure', '-root',
         source / name.removeprefix('src/'), '-cache-dir', cache / 'cipd',
         '-ensure-file', '-'], source, environment, input=ensure, text=True)
    return prepareWindowsGeneratedOutputs(source, cache)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, required=True)
    parser.add_argument('--cache-dir', type=Path, required=True)
    parser.add_argument('--toolchain-archive', type=Path,
                        help='SDK ZIP named with the hash emitted by package_from_installed.py')
    parser.add_argument('--prepare-only', action='store_true')
    parser.add_argument('--jobs', type=int, default=12)
    parser.add_argument('--host-sdk', type=Path,
                        help='macOS SDK for native build generators')
    parser.add_argument('--developer-dir', type=Path,
                        help='Full Xcode Contents/Developer for native build generators')
    args = parser.parse_args()
    if sys.version_info < (3, 12) or platform.system() != 'Darwin' or platform.machine() != 'arm64':
        parser.error('Use Python 3.12+ on a macOS ARM64 host')
    source, cache = args.source_root.resolve(), args.cache_dir.resolve()
    if not all(path.is_relative_to(MANAGED_TMP) for path in (source, cache)):
        parser.error('Source and cache must be inside managed workspace scratch')
    if not 1 <= args.jobs <= 32:
        parser.error('--jobs must be between 1 and 32')
    version = dict(line.split('=', 1) for line in (source / 'chrome/VERSION').read_text().splitlines())
    if '.'.join(version[key] for key in ('MAJOR', 'MINOR', 'BUILD', 'PATCH')) != VERSION:
        parser.error('Expected the exact Chromium ' + VERSION + ' source')
    for destination, canonical in (
        ('net/ssl/panda_tls_config.h', 'panda/tls/panda_tls_config.h'),
        ('third_party/blink/renderer/platform/graphics/panda_surface_noise.h',
         'panda/fingerprint/panda_surface_noise.h'),
    ):
        if not (source / destination).is_file() or (source / destination).read_bytes() != (ROOT / canonical).read_bytes():
            parser.error('Apply the complete current Panda patches before building')
    cache.mkdir(parents=True, exist_ok=True)
    environment = dict(os.environ)
    environment.update(TMPDIR=str(cache), CDS_CLANG_BUCKET_OVERRIDE=CLANG_BUCKET,
                       DEPOT_TOOLS_UPDATE='0')
    environment['PATH'] = str(Path(sys.executable).parent) + os.pathsep + environment.get('PATH', '')
    if args.developer_dir:
        environment['DEVELOPER_DIR'] = str(args.developer_dir.resolve())
    generatedOutputDigest = prepareWindowsTools(source, cache, environment)
    report = dict(chromiumVersion=VERSION, target='windows-x64', stage='prepared',
                  preparedTime=datetime.now(timezone.utc).isoformat(),
                  fullChromiumBuilt=False, jobs=args.jobs,
                  windowsGeneratedOutputLockSha256=generatedOutputDigest,
                  patchSha256={path.name: fileDigest(path)
                               for path in sorted((ROOT / 'patches/extra/panda').glob('*.patch'))})
    reportPath = source / 'panda-windows-build-state.json'
    reportPath.write_text(json.dumps(report, indent=2) + '\n')
    if args.prepare_only:
        return
    archive = args.toolchain_archive.resolve() if args.toolchain_archive else None
    if not archive or not archive.is_file() or not re.fullmatch(r'[0-9a-f]{10,40}\.zip', archive.name):
        parser.error('A real packaged Windows SDK --toolchain-archive is required')
    if not archive.is_relative_to(MANAGED_TMP):
        parser.error('Toolchain archive must be in managed workspace scratch')
    toolchainScript = (source / 'build/vs_toolchain.py').read_text()
    expectedHash = re.search(r"^TOOLCHAIN_HASH = '([0-9a-f]+)'", toolchainScript, re.M).group(1)
    environment['DEPOT_TOOLS_WIN_TOOLCHAIN_BASE_URL'] = str(archive.parent)
    environment['GYP_MSVS_HASH_' + expectedHash] = archive.stem
    run([sys.executable, source / 'build/vs_toolchain.py', 'update', '--force'], source, environment)
    report['toolchainArchiveSha256'] = fileDigest(archive)
    output = source / 'out/PandaWindows148'
    output.mkdir(parents=True, exist_ok=True)
    flags = (ROOT / 'flags.gn').read_text() + '\n' + (ROOT / 'panda/windows.args.gn').read_text()
    if args.host_sdk:
        sdk = args.host_sdk.resolve()
        if not (sdk / 'SDKSettings.plist').is_file():
            parser.error('--host-sdk must be a complete macOS SDK')
        flags += '\nmac_sdk_path = ' + json.dumps(str(sdk)) + '\n'
    (output / 'args.gn').write_text(flags)
    runtimeList = cache / 'windows-runtime-targets.txt'
    runtimeList.write_text('//chrome:chrome\n')
    run([source / 'buildtools/mac/gn', 'gen', output, '--fail-on-unused-args',
         '--runtime-deps-list-file=' + str(runtimeList)], source, environment)
    report.update(stage='building', buildArgsSha256=fileDigest(output / 'args.gn'))
    reportPath.write_text(json.dumps(report, indent=2) + '\n')
    run([source / 'third_party/ninja/ninja', '-C', output, '-j', args.jobs, 'chrome'], source, environment)
    for name in ('chrome.exe', 'chrome.dll'):
        if not (output / name).is_file():
            raise RuntimeError('Ninja returned without ' + name)
    report.update(stage='built', fullChromiumBuilt=True,
                  builtTime=datetime.now(timezone.utc).isoformat(),
                  executableSha256=fileDigest(output / 'chrome.exe'),
                  engineSha256=fileDigest(output / 'chrome.dll'))
    reportPath.write_text(json.dumps(report, indent=2) + '\n')
    print(output / 'chrome.exe', flush=True)


if __name__ == '__main__':
    main()
