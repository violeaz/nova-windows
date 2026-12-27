"""Package the locally built Windows binaries using only the official data payload."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "output"
VERSION = "1.0.6.2"
DATA_SHA256 = "29c77dbf00c9a60776fb171039d16cff3d927209948fb2120dd5ee9ca55901f0"
FRONTEND = ("weasel.dll weaselx64.dll NovaServer.exe WeaselDeployer.exe "
            "WeaselSetup.exe NovaPlugins.exe start_service.bat stop_service.bat "
            "WeaselLanguageProfile.ps1 nova.nsi").split()


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def run(*cmd, cwd=ROOT):
    subprocess.run(cmd, cwd=cwd, check=True)


def extract(exe, destination, *files):
    run(OUT / "7z.exe", "x", "-y", "-o" + str(destination), exe, *files)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("official", type=Path, help="Original Nova 1.0.6.2 NSIS installer")
    parser.add_argument("--plugins", type=Path, default=ROOT.parent / "nova-windows-plugins")
    parser.add_argument("--engine", type=Path, default=ROOT / "build/compat-engine/runtime")
    parser.add_argument("--stage", type=Path, default=ROOT / "build" / ("package-" + VERSION))
    parser.add_argument("--bash", type=Path, default=Path("C:/Program Files/Git/bin/bash.exe"))
    parser.add_argument("--makensis", default="makensis.exe")
    parser.add_argument("--stage-only", action="store_true")
    args = parser.parse_args()
    stage = args.stage.resolve()
    if stage.exists():
        raise SystemExit(f"Choose a new staging directory, already exists: {stage}")
    if digest(args.official) != DATA_SHA256:
        raise SystemExit("Unexpected official installer hash")
    stage.mkdir(parents=True)
    archives = stage / "archives"
    archives.mkdir()
    for file in FRONTEND:
        shutil.copyfile(OUT / file, stage / file)
    shutil.copyfile(ROOT / "LICENSE.txt", stage / "LICENSE.txt")
    for file in ["rime.dll", "rime_deployer.exe", "ggml.dll", "ggml-base.dll", "ggml-cpu-x64.dll"]:
        if not (args.engine / file).is_file():
            raise FileNotFoundError(file)
    shutil.copytree(args.engine, stage, dirs_exist_ok=True)
    extract(args.official.resolve(), stage, r"data\*")
    data = stage / "nova-data"
    (stage / "data").rename(data)
    run(args.bash, "nova/prepare-windows-schema.sh", stage.as_posix() + "/nova-data")
    run(sys.executable, args.plugins / "bundle.py", data / "plugins", "--archives", archives)
    for file in (ROOT / "nova/help.html", OUT / "data/weasel.yaml"):
        shutil.copyfile(file, data / file.name)
    if args.stage_only:
        return
    run(args.makensis, "/V2", "/DNOVA_VERSION=" + VERSION, "/DNOVA_VI_VERSION=" + VERSION,
        "/DMUI_ICON=" + str(ROOT / "resource/weasel.ico"), "nova.nsi", cwd=stage)
    installer = archives / f"Nova-{VERSION}-installer.exe"
    with tempfile.TemporaryDirectory(prefix="verify-", dir=stage) as tmp:
        extracted = Path(tmp)
        extract(installer, extracted)
        payload = {}
        for file in stage.rglob("*"):
            rel = file.relative_to(stage)
            if not file.is_file() or rel.parts[0] in (extracted.name, "archives", "nova.nsi"):
                continue
            if rel.parts[0] == "nova-data":
                rel = Path("data", *rel.parts[1:])
            expected = digest(file)
            if expected != digest(extracted / rel):
                raise ValueError("Payload mismatch: " + str(rel))
            payload[rel.as_posix()] = expected
    print("Verified", len(payload), "payload files")
    installer = installer.rename(archives / f"Nova-{VERSION}-custom-installer.exe")
    checksum = digest(installer)
    (archives / (installer.name + ".sha256")).write_text(
        f"{checksum}  {installer.name}\n", encoding="ascii")
    report = {"version": VERSION, "installer": installer.name, "sha256": checksum,
              "bytes": installer.stat().st_size, "official_data_installer": DATA_SHA256,
              "plugin_package": digest(archives / "sp-context-typos.novaplugin"),
              "payload": dict(sorted(payload.items()))}
    (archives / f"Nova-{VERSION}-custom-build-report.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(installer, checksum)


if __name__ == "__main__":
    main()
