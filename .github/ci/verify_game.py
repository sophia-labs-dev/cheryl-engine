"""Package and run the standalone SDK game outside its build and dependency prefixes."""

import json
import os
from pathlib import Path
import re
import subprocess
import tarfile
import tempfile
import zipfile

from package import check_symlinks, runtime_files, runtime_imports, runtime_key, system_runtime


def runtime_environment(metadata, environment):
    result = dict(environment)
    for name in ("LD_LIBRARY_PATH", "LD_PRELOAD", "LD_AUDIT"):
        result.pop(name, None)
    if metadata["system"] == "Windows":
        system_root = result.get("SystemRoot") or result.get("WINDIR")
        if not system_root:
            raise ValueError("Packaged game verification requires the Windows SystemRoot")
        root = Path(system_root)
        result["PATH"] = os.pathsep.join(map(str, (root / "System32", root, root / "System32/Wbem")))
    return result


def check_game(executable, metadata, environment):
    root = executable.parent.parent.resolve()
    check_symlinks(root, allow_symlinks=metadata["system"] != "Windows")
    for path in root.rglob("*"):
        if path.is_file() and path.suffix.lower() in {".h", ".hpp", ".a", ".lib", ".cmake", ".pc"}:
            raise ValueError(f"Game package contains SDK development files: {path.relative_to(root)}")
    if not (executable.parent / "sdk-game-assets/message.txt").is_file():
        raise ValueError("Game package is missing its declared assets")
    if not (root / "share/licenses/cheryl/LICENSE").is_file():
        raise ValueError("Game package is missing Cheryl redistribution notices")
    system = metadata["system"]
    libraries = runtime_files(root, system) if system == "Windows" else {}
    if system == "Linux":
        for directory in ("lib", "lib64"):
            for path in sorted((root / directory).rglob("*.so*")):
                if not path.is_file():
                    continue
                if path.name in libraries and libraries[path.name].resolve() != path.resolve():
                    raise ValueError(f"Game package has conflicting shared runtimes: {path.name}")
                libraries[path.name] = path
    binaries = {executable.resolve(), *(path.resolve() for path in libraries.values())}
    imports_by_binary = {binary: runtime_imports(binary, system) for binary in sorted(binaries)}
    required = {runtime_key(name, system) for imports in imports_by_binary.values() for name in imports}
    for binary, imports in imports_by_binary.items():
        for name in imports:
            if Path(name).name != name or "\\" in name:
                raise ValueError(f"Game imports a non-relocatable runtime path: {name}")
            if not system_runtime(name, system) and runtime_key(name, system) not in libraries:
                raise ValueError(f"Game package is missing a required shared runtime: {binary.name}: {name}")
        if system != "Linux":
            continue
        dynamic = subprocess.run(["readelf", "-d", binary], check=True, capture_output=True, text=True,
                                 env=environment).stdout
        for entry in re.findall(r"\((?:RUNPATH|RPATH)\).*?\[(.*?)\]", dynamic):
            for search in entry.split(":"):
                relative = search.removeprefix("$ORIGIN").removeprefix("${ORIGIN}")
                if (not search.startswith(("$ORIGIN/", "${ORIGIN}/")) and search not in {"$ORIGIN", "${ORIGIN}"}
                        or not (binary.parent / relative.lstrip("/")).resolve().is_relative_to(root)):
                    raise ValueError(f"Game runtime search path escapes its package: {binary.name}: {search}")
        if not imports:
            continue
        loaded = subprocess.run(["ldd", binary], check=True, capture_output=True, text=True,
                                env=runtime_environment(metadata, environment)).stdout
        for line in loaded.splitlines():
            match = re.match(r"\s*(\S+)\s+=>\s+(.+)", line)
            if not match:
                continue
            name, location = match.groups()
            location = re.sub(r"\s+\(0x[0-9a-fA-F]+\)\s*$", "", location).strip()
            if location == "not found":
                raise ValueError(f"Packaged game cannot load {name} required by {binary.name}")
            # Dependencies behind excluded platform interfaces remain host-owned.
            if (runtime_key(name, system) in required and not system_runtime(name, system)
                    and not Path(location).resolve().is_relative_to(root)):
                raise ValueError(f"Packaged game loads a runtime outside its package: {name}: {location}")


def package_game(build, work_root, metadata, environment):
    build, work_root = Path(build).resolve(), Path(work_root).resolve()
    if work_root.is_relative_to(build):
        raise ValueError("Game relocation must be outside its build directory")
    work_root.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="archive-", dir=work_root))
    generator, pattern = ("ZIP", "*.zip") if metadata["system"] == "Windows" else ("TGZ", "*.tar.gz")
    subprocess.run(["cpack", "--config", build / "CPackConfig.cmake", "-G", generator,
                    "-C", metadata["configuration"], "-B", output], cwd=build, env=environment, check=True)
    archives = list(output.glob(pattern))
    if len(archives) != 1:
        raise ValueError("Expected one packaged game archive")
    extracted = Path(tempfile.mkdtemp(prefix="relocated-", dir=work_root))
    if generator == "ZIP":
        with zipfile.ZipFile(archives[0]) as archive:
            for name in archive.namelist():
                if not (extracted / name).resolve().is_relative_to(extracted):
                    raise ValueError("Invalid game archive path")
            archive.extractall(extracted)
    else:
        with tarfile.open(archives[0]) as archive:
            archive.extractall(extracted, filter="data")
    name = "sdk-game.exe" if metadata["system"] == "Windows" else "sdk-game"
    executables = [path for path in extracted.rglob(name) if path.is_file() and path.parent.name == "bin"]
    if len(executables) != 1:
        raise ValueError("Expected one installed SDK game executable")
    executable = executables[0]
    check_game(executable, metadata, environment)
    state = {"executable": executable.relative_to(work_root).as_posix(), "system": metadata["system"],
             "configuration": metadata["configuration"]}
    (work_root / "game-package.json").write_text(json.dumps(state, indent=2) + "\n", encoding="utf-8")
    return executable


def run_game(work_root, metadata, environment):
    work_root = Path(work_root).resolve()
    state = json.loads((work_root / "game-package.json").read_text(encoding="utf-8"))
    if any(state[name] != metadata[name] for name in ("system", "configuration")):
        raise ValueError("Packaged game does not match the SDK configuration")
    executable = (work_root / state["executable"]).resolve()
    if not executable.is_relative_to(work_root) or not executable.is_file():
        raise ValueError("Packaged game executable is missing or outside its verification directory")
    cwd = Path(tempfile.mkdtemp(prefix="unrelated-cwd-", dir=work_root))
    subprocess.run([executable], cwd=cwd, env=runtime_environment(metadata, environment), check=True, timeout=120)
    return executable
