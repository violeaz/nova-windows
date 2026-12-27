"""Rebuild a private Windows engine using cached source archives, without touching the installed IME."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
from zipfile import ZipFile

SETUP = Path(__file__).resolve().parent
ROOT = SETUP.parents[1]
CACHE = ROOT / 'build/nova-upstream'
OUT = ROOT / 'build/compat-engine'
LR = OUT / 'librime'
GG = OUT / 'ggml-install'
PINS = dict(re.findall(r'^set "(\w+)=(.+)"', (SETUP/'versions.bat').read_text(encoding='utf-8-sig'), re.M))


def run(*args, cwd=ROOT):
    print('+', *args, flush=True)
    subprocess.run(args, check=True, cwd=cwd)


def msvc():
    where = Path(os.environ['ProgramFiles(x86)'])/'Microsoft Visual Studio/Installer/vswhere.exe'
    vs = Path(subprocess.check_output([where, '-latest', '-products', '*', '-requires',
        'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath'],
        text=True).strip())
    vc = vs/'VC/Auxiliary/Build/vcvars64.bat'
    command = f'call "{vc}" -vcvars_ver=14.44 >nul && set'
    env = subprocess.check_output(command, shell=True, text=True, encoding='mbcs', errors='replace')
    for line in env.splitlines():
        name, _, value = line.partition('=')
        if name.upper() in ('PATH', 'INCLUDE', 'LIB', 'LIBPATH', 'WINDOWSSDKDIR', 'WINDOWSSDKVERSION',
                            'VCINSTALLDIR', 'VCTOOLSINSTALLDIR', 'VSINSTALLDIR', 'VISUALSTUDIOVERSION'):
            os.environ[name] = value
    tools = vs/'Common7/IDE/CommonExtensions/Microsoft/CMake'
    os.environ['PATH'] = os.pathsep.join([str(tools/'CMake/bin'), str(tools/'Ninja'), os.environ['PATH']])


def unpack(archive, root, target):
    with ZipFile(CACHE/(archive+'.zip')) as z:
        for item in z.infolist():
            if not item.filename.startswith(root+'/'):
                raise ValueError(f'Unexpected source revision {item.filename} in {archive}')
            if item.is_dir():
                continue
            file = target/item.filename[len(root)+1:]
            if not file.resolve().is_relative_to(target.resolve()):
                raise ValueError(file)
            file.parent.mkdir(exist_ok=True, parents=True)
            file.write_bytes(z.read(item))


def patch(target, path):
    run('git', 'apply', '--whitespace=nowarn', '--directory='+target.relative_to(ROOT).as_posix(), path)


def sources(shared):
    mac = shared / 'nova-lm'
    lua = LR/'plugins/lua'
    lm = LR/'plugins/nova-lm'
    # Never patch the source cache. The stamp is written only after both patches
    # succeed. Re-extract the pinned sources before applying a changed patch.
    archives = [('librime', 'librime-'+PINS['LIBRIME_SHA'], LR),
                ('lua', 'librime-lua-'+PINS['LUA_SHA'], lua),
                ('lua-deps', 'librime-lua-'+PINS['LUA_THIRDPARTY_SHA'], lua/'thirdparty'),
                ('octagram', 'librime-octagram-'+PINS['OCTAGRAM_SHA'], LR/'plugins/octagram')]
    deps = CACHE/'rime-deps.7z'
    stamp = LR/'.sources'
    core = mac/'librime-nova.patch'
    gc = mac/'librime-lua-gc.patch'
    digest = hashlib.sha256((repr(archives)+PINS['RIMEDEPS_SHA256']).encode()+core.read_bytes()+gc.read_bytes()).hexdigest()
    if not stamp.exists() or stamp.read_text() != digest:
        if hashlib.sha256(deps.read_bytes()).hexdigest() != PINS['RIMEDEPS_SHA256']:
            raise ValueError('rime-deps.7z checksum mismatch')
        for name, root, target in archives:
            unpack(name, root, target)
        seven = shutil.which('7z') or Path(os.environ['ProgramFiles'])/'7-Zip/7z.exe'
        run(seven, 'x', '-y', '-bd', '-o'+str(LR), deps)
        patch(LR, core)
        patch(lua, gc)
        stamp.write_text(digest)
    lm.mkdir(exist_ok=True)
    for name in ['nova_lm.cc', 'tree_lm.h', 'tree_lm_iface.h', 'beam_policy.h',
                 'mixed_tokenizer.h', 'nova_context_helpers.h']:
        shutil.copyfile(mac/name, lm/name)
    shutil.copyfile(mac/'build-win.cmake', lm/'CMakeLists.txt')
    shutil.copyfile(SETUP/'patches/nova_backend_win.h', lm/'nova_backend_win.h')
    shutil.copyfile(ROOT/'include/NovaModelApi.h', lm/'NovaModelApi.h')
    patch(lm, SETUP/'patches/nova-lm-gpu-backend.patch')
    patch(lm, SETUP/'nova-lm-windows.patch')


def ggml(vulkan, jobs):
    src = CACHE/'ggml'/('ggml-'+PINS['GGML_SHA'])
    if vulkan:
        sdk = Path(os.environ.get('VULKAN_SDK', ROOT/'build/vulkan-sdk'))
        if not (sdk/'Bin/glslc.exe').exists():
            raise FileNotFoundError('Set VULKAN_SDK or use --cpu-only')
        os.environ['VULKAN_SDK'] = str(sdk)
        os.environ['PATH'] = str(sdk/'Bin')+os.pathsep+os.environ['PATH']
    build = OUT/('ggml-vk' if vulkan else 'ggml-cpu')
    run('cmake', '-S', src, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        '-DCMAKE_INSTALL_PREFIX='+str(GG), '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded',
        '-DGGML_VULKAN='+('ON' if vulkan else 'OFF'), '-DGGML_BACKEND_DL=ON', '-DBUILD_SHARED_LIBS=ON',
        '-DGGML_NATIVE=OFF', '-DGGML_OPENMP=OFF', '-DGGML_CPU_ALL_VARIANTS=ON', '-DGGML_CPU_REPACK=ON',
        '-DGGML_LLAMAFILE=ON', '-DGGML_BUILD_TESTS=OFF', '-DGGML_BUILD_EXAMPLES=OFF')
    run('cmake', '--build', build, '--target', 'install', '-j', jobs)


def build_engine(vulkan, jobs):
    build = OUT/'rime-build'
    dist = OUT/'rime-install'
    boost = CACHE/'boost'/('boost-'+PINS['BOOST_VER'].replace('_', '.'))
    run('cmake', '-S', LR, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        '-DCMAKE_INSTALL_PREFIX='+dist.as_posix(), '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded',
        '-DCMAKE_C_FLAGS=/DWIN32 /D_WINDOWS /W3 /utf-8', '-DCMAKE_CXX_FLAGS=/DWIN32 /D_WINDOWS /W3 /GR /EHsc /utf-8',
        '-DBUILD_STATIC=ON', '-DBUILD_SHARED_LIBS=ON', '-DBUILD_TEST=OFF', '-DENABLE_LOGGING=ON',
        '-DBoost_INCLUDE_DIR='+str(boost), '-DCMAKE_PREFIX_PATH='+str(LR), '-DNOVA_GGML_DIR='+GG.as_posix(),
        '-DNOVA_GGML_SHARED=ON')
    run('cmake', '--build', build, '--target', 'install', '-j', jobs)
    stage = OUT/('runtime' if vulkan else 'runtime-cpu')
    stage.mkdir(exist_ok=True)
    for file in [dist/'lib/rime.dll', dist/'bin/rime_deployer.exe', GG/'bin/ggml.dll', GG/'bin/ggml-base.dll',
                 *(GG/'bin').glob('ggml-cpu-*.dll')]:
        shutil.copy2(file, stage)
    if not (stage/'ggml-cpu-x64.dll').exists():
        raise FileNotFoundError('Missing baseline CPU backend')
    if vulkan:
        dest = stage/'backends/vulkan'
        dest.mkdir(parents=True, exist_ok=True)
        shutil.copy2(GG/'bin/ggml-vulkan.dll', dest)
    print('Engine ready in', stage)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--shared', type=Path, required=True, help='Path to pinned nova-macos checkout')
    parser.add_argument('--jobs', default='6')
    parser.add_argument('--cpu-only', action='store_true')
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    sources(args.shared)
    msvc()
    ggml(not args.cpu_only, args.jobs)
    build_engine(not args.cpu_only, args.jobs)
