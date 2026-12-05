"""Check relocated SDK consumers with their declared native prerequisites."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import zipfile

from package import check_contents, check_runtime_imports, external_runtimes, system_runtime
from verify_game import package_game, run_game


def check_relocated_runtimes(sdk, metadata, *, environment=None):
    if metadata["system"] != "Linux":
        return
    files = {path for path in (sdk / "lib").glob("*.so*") if path.is_file()}
    libraries = {path.resolve() for path in files}
    required = {path.name for path in files}
    external = external_runtimes(metadata)
    for library in sorted(libraries):
        dynamic = subprocess.run(["readelf", "-d", library], check=True, capture_output=True, text=True).stdout
        paths = re.findall(r"\((?:RUNPATH|RPATH)\).*?\[(.*?)\]", dynamic)
        if paths != ["$ORIGIN"]:
            raise ValueError(f"SDK library requires a relative runtime search path: {library.name}: {paths}")
        required.update(re.findall(r"\(NEEDED\).*?\[([^]]+)\]", dynamic))
    # External native prerequisites and their dependencies remain host-owned.
    # SDK-owned runtimes must still resolve inside the relocated SDK.
    for library in sorted(libraries):
        loaded = subprocess.run(["ldd", library], check=True, capture_output=True, text=True,
                                env=environment).stdout
        for line in loaded.splitlines():
            match = re.match(r"\s*(\S+)\s+=>\s+(.+)", line)
            if not match:
                continue
            name, location = match.groups()
            location = re.sub(r"\s+\(0x[0-9a-fA-F]+\)\s*$", "", location).strip()
            if location == "not found":
                raise ValueError(f"Relocated SDK cannot load {name} required by {library.name}")
            if (name in required and name not in external and not system_runtime(name, "Linux")
                    and not Path(location).resolve().is_relative_to(sdk.resolve())):
                raise ValueError(f"Relocated SDK loads {name} outside its package: {location}")


def dependency_prefixes(producer, supplied):
    """Reuse prepared native packages without reusing any producer targets."""
    cache = producer / "CMakeCache.txt"
    values = {}
    if cache.is_file():
        for line in cache.read_text(encoding="utf-8").splitlines():
            match = re.match(r"(CMAKE_PREFIX_PATH|VCPKG_INSTALLED_DIR|VCPKG_TARGET_TRIPLET):[^=]+=(.*)", line)
            if match:
                values[match[1]] = match[2]
    prefixes = [str(path.resolve()) for path in supplied]
    prefixes.extend(filter(None, values.get("CMAKE_PREFIX_PATH", "").split(";")))
    if values.get("VCPKG_INSTALLED_DIR") and values.get("VCPKG_TARGET_TRIPLET"):
        prefixes.append((Path(values["VCPKG_INSTALLED_DIR"]) / values["VCPKG_TARGET_TRIPLET"]).as_posix())
    return list(dict.fromkeys(prefixes))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--packages", type=Path, required=True)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--producer-build", type=Path, required=True)
    parser.add_argument("--dependency-prefix", type=Path, action="append", default=[])
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    parser.add_argument("--phase", choices=("all", "build", "test"), default="all")
    args = parser.parse_args()
    source = args.source.resolve()
    packages = args.packages.resolve()
    build = args.build_dir.resolve()
    hermetic_build = build.parent / (build.name + "-hermetic")
    hermetic_source = build.parent / (build.name + "-standalone-source")
    extracted = build.parent / (build.name + "-relocated-sdk")
    if args.phase != "test":
        digest, name = (packages / "SHA256SUMS").read_text(encoding="utf-8").strip().split("  ")
        archive_path = packages / name
        if archive_path.parent != packages:
            raise ValueError("Invalid archive filename")
        with archive_path.open("rb") as contents:
            if hashlib.file_digest(contents, "sha256").hexdigest() != digest:
                raise ValueError("SDK checksum mismatch")
        extracted.mkdir(parents=True)
        if archive_path.suffix == ".zip":
            with zipfile.ZipFile(archive_path) as archive:
                for name in archive.namelist():
                    if not (extracted / name).resolve().is_relative_to(extracted.resolve()):
                        raise ValueError("Invalid SDK archive path")
                archive.extractall(extracted)
        else:
            with tarfile.open(archive_path) as archive:
                archive.extractall(extracted, filter="data")
    roots = list(extracted.iterdir())
    if len(roots) != 1:
        raise ValueError("Expected one SDK root")
    sdk = roots[0]
    metadata = json.loads((sdk / "SDK-MANIFEST.json").read_text(encoding="utf-8"))
    native_prefixes = dependency_prefixes(args.producer_build, args.dependency_prefix)
    environment = os.environ.copy()
    debug = metadata["configuration"] == "Debug"
    if metadata["system"] == "Windows":
        subdirectories = ("debug/bin", "bin") if debug else ("bin",)
        directories = [str(sdk / "bin"), *(str(Path(prefix) / name)
                        for prefix in native_prefixes for name in subdirectories)]
        environment["PATH"] = os.pathsep.join(filter(None, (*directories, environment.get("PATH", ""))))
    elif native_prefixes:
        subdirectories = ("debug/lib", "debug/lib64", "lib", "lib64") if debug else ("lib", "lib64")
        directories = [str(Path(prefix) / name) for prefix in native_prefixes for name in subdirectories]
        environment["LD_LIBRARY_PATH"] = os.pathsep.join(filter(None, (*directories, environment.get("LD_LIBRARY_PATH", ""))))
    if args.phase != "test":
        check_contents(sdk, metadata)
        check_runtime_imports(sdk, metadata)
        check_relocated_runtimes(sdk, metadata, environment=environment)
        # Source and producer build paths must never be required by the import files.
        for config in sdk.rglob("*.cmake"):
            contents = config.read_text(encoding="utf-8")
            if any(path.resolve().as_posix() in contents for path in (source, args.producer_build)):
                raise ValueError(f"SDK leaks a producer path: {config}")
    commands = []
    if args.phase != "test":
        prefix_argument = "-DCMAKE_PREFIX_PATH=" + ";".join((str(sdk), *native_prefixes))
        configure = ["cmake", "-S", source / ".github/ci/sdk-consumer", "-B", build, "-G", "Ninja",
                     prefix_argument, f"-DCHERYL_REPOSITORY_ROOT={source.as_posix()}",
                     f"-DCMAKE_BUILD_TYPE={metadata['configuration']}"]
        if metadata["system"] == "Windows" and environment.get("CMAKE_CXX_COMPILER_LAUNCHER") == "ccache":
            configure += ["-DCMAKE_POLICY_DEFAULT_CMP0141=NEW",
                          "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>"]
        # Copy a complete tiny project outside the repository. It has no source
        # header paths, test fixtures, or producer target access. External native
        # prerequisites are resolved from the consumer's dependency environment.
        shutil.copytree(source / ".github/ci/sdk-consumer/standalone", hermetic_source)
        hermetic_configure = ["cmake", "-S", hermetic_source, "-B", hermetic_build, "-G", "Ninja",
                              prefix_argument, f"-DCMAKE_BUILD_TYPE={metadata['configuration']}",
                              "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF", "-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF"]
        if metadata["system"] == "Windows":
            hermetic_configure.append("-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
        if native_prefixes:
            hermetic_configure.append(f"-DCHERYL_GAME_NATIVE_PREFIX={native_prefixes[-1]}")
        commands.extend([configure, hermetic_configure,
                         ["cmake", "--build", build, "--parallel", str(args.jobs)],
                         ["cmake", "--build", hermetic_build, "--parallel", str(args.jobs)]])
    if args.phase != "build":
        commands.append(["ctest", "--test-dir", build, "--parallel", str(args.jobs), "--no-tests=error", "--timeout", "120",
                         "--output-on-failure", "--output-junit", build / "junit.xml"])
        commands.append(["ctest", "--test-dir", hermetic_build, "--parallel", str(args.jobs), "--no-tests=error", "--timeout", "120",
                         "--output-on-failure", "--output-junit", hermetic_build / "junit.xml"])
    for command in commands:
        print("+ " + subprocess.list2cmdline(list(map(str, command))), flush=True)
        subprocess.run(command, env=environment, check=True)
    game_work = build.parent / (build.name + "-packaged-game")
    if args.phase != "test":
        package_game(hermetic_build, game_work, metadata, environment)
    if args.phase != "build":
        run_game(game_work, metadata, environment)


if __name__ == "__main__":
    main()
