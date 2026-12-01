#!/usr/bin/env python3
"""Build against staged KWin packages; never install or load the resulting plugin."""

import argparse
import hashlib
import pathlib
import platform
import shlex
import subprocess
import urllib.request


PACKAGES = {
    "6.3": (
        "6.3.4-0ubuntu2",
        "422ee02866a88e470cc371cb70f4a8263549bf8e220a32690bd49a54351c8073",
        "cc4e343c9451a5516f4243c78651ec77764c6ad088d0cbd855fea280cd26f155",
    ),
    "6.4": (
        "6.4.5-0ubuntu3",
        "dd8b5d6e609b28534dede9cf7ddd65a184e3584437045bb5c3b293c835de9273",
        "3a1d270cb189b53cf75e0f7dec67350ef3f772253e1fe57e064feea185b61590",
    ),
}
PACKAGE_BASE = "https://mirrors.edge.kernel.org/ubuntu/pool/universe/k/kwin/"
HEADER_URL = "https://raw.githubusercontent.com/KDE/kwin/v6.4.5/src/a11ykeyboardmonitor.h"
HEADER_SHA256 = "49c21dc70d226de2498ac85a4b842f30d0af9da420eac392a3450a7ae96b67f4"


def run(*args):
    print("+", shlex.join(str(arg) for arg in args), flush=True)
    subprocess.run([str(arg) for arg in args], check=True)


def download(url, destination, checksum):
    if not destination.exists():
        temporary = destination.with_suffix(destination.suffix + ".part")
        with urllib.request.urlopen(url, timeout=30) as response:
            temporary.write_bytes(response.read())
        if hashlib.sha256(temporary.read_bytes()).hexdigest() != checksum:
            raise RuntimeError(f"Checksum mismatch: {url}")
        temporary.replace(destination)
    if hashlib.sha256(destination.read_bytes()).hexdigest() != checksum:
        raise RuntimeError(f"Checksum mismatch: {destination}")


def check_headers(build, prefix):
    """Reject accidental compilation against headers from the installed KWin."""
    dependencies = list((build / "src/kwin").rglob("*.o.d"))
    if not dependencies:
        raise RuntimeError("No compiler dependency files; use the Unix Makefiles generator")
    staged = str(prefix / "include/kwin") + "/"
    found = False
    for dependency in dependencies:
        paths = shlex.split(dependency.read_text().replace("\\\n", ""))
        for path in paths:
            if path.startswith("/usr/include/kwin/"):
                raise RuntimeError(f"Installed KWin header leaked into build: {path}")
            found |= path.startswith(staged)
    if not found:
        raise RuntimeError("Compiler dependencies contain no staged KWin headers")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", choices=PACKAGES, required=True)
    parser.add_argument("--work-dir", type=pathlib.Path,
                        default=pathlib.Path("build-stateful-swipes/compatibility"))
    parser.add_argument("--jobs", type=int, default=3)
    args = parser.parse_args()
    if platform.machine() not in ("x86_64", "amd64"):
        parser.error("These pinned Ubuntu packages are for amd64")
    if args.jobs < 1:
        parser.error("--jobs must be positive")

    source = pathlib.Path(__file__).resolve().parents[2]
    work = args.work_dir.resolve()
    work.mkdir(parents=True, exist_ok=True)
    version, dev_sha, library_sha = PACKAGES[args.version]
    root = work / version
    for package, checksum in (("kwin-dev", dev_sha), ("libkwin6", library_sha)):
        name = f"{package}_{version}_amd64.deb"
        archive = work / name
        download(PACKAGE_BASE + name, archive, checksum)
        run("dpkg-deb", "-x", archive, root)

    flags = ""
    if args.version == "6.4":
        # Ubuntu's 6.4.5 kwin-dev omits a header included by keyboard_input.h.
        # Supply the exact upstream header only to this isolated build.
        extra = root / "source-headers"
        extra.mkdir(exist_ok=True)
        download(HEADER_URL, extra / "a11ykeyboardmonitor.h", HEADER_SHA256)
        flags = "-I" + shlex.quote(str(extra))

    prefix = root / "usr"
    build = work / f"build-{args.version}"
    run("cmake", "-S", source, "-B", build, "-G", "Unix Makefiles",
        "-DBUILD_KWIN_EFFECT=ON", "-DBUILD_TESTS=ON",
        "-DBUILD_KWIN_INTEGRATION_TESTS=OFF", "-DCMAKE_BUILD_TYPE=Debug",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        f"-DKWin_DIR={prefix}/lib/x86_64-linux-gnu/cmake/KWin",
        f"-DCMAKE_CXX_FLAGS={flags}")
    run("cmake", "--build", build, "-j", args.jobs)
    check_headers(build, prefix)
    run("ctest", "--test-dir", build, "--output-on-failure")
    print(f"KWin {version}: build and unit tests passed; plugin not loaded.", flush=True)


if __name__ == "__main__":
    main()
