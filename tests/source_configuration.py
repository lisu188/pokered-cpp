"""Exercise the standalone CMake graph using names only, with no cartridge."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def verify(cmake, generator, platform, toolset):
    with tempfile.TemporaryDirectory(prefix="red source ") as temp:
        base = Path(temp).resolve()
        source = base / "checkout"
        build = base / "build"
        game = source / "translated"
        game.mkdir(parents=True)
        (source / "cmake").mkdir()
        shutil.copyfile(ROOT / "CMakeLists.txt", source / "CMakeLists.txt")
        module = source / "cmake" / "Cartridge.cmake"
        shutil.copyfile(ROOT / "cmake" / module.name, module)
        # CMake checks file existence. The test only requests its codemodel.
        for folder in ("include", "src"):
            (source / folder).mkdir()
        for path in (ROOT / "src").glob("*.cpp"):
            (source / "src" / path.name).touch()
        expected = {"assets.cpp", *(f"bank{i:02}.cpp" for i in range(65))}
        for name in expected - {"bank64.cpp"}:
            (game / name).touch()
        (game / "memory.hpp").touch()

        api = build / ".cmake" / "api" / "v1"
        (api / "query").mkdir(parents=True)
        (api / "query" / "codemodel-v2").touch()
        args = [cmake, "-S", str(source), "-B", str(build), "-G", generator,
                "-DRED_BUILD_SDL=OFF", "-DBUILD_TESTING=OFF",
                "-DCMAKE_DISABLE_FIND_PACKAGE_Python3=TRUE"]
        if platform:
            args.extend(["-A", platform])
        if toolset:
            args.extend(["-T", toolset])

        def configure(*extra, failure=None):
            result = subprocess.run([*args, *extra], stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True, errors="replace")
            if failure:
                if not result.returncode or failure not in result.stdout:
                    raise RuntimeError(f"Expected {failure!r}\n{result.stdout}")
                return
            if result.returncode:
                raise RuntimeError(result.stdout)
            reply = api / "reply"
            model = json.loads(next(reply.glob("codemodel-v2-*.json")).read_text(encoding="utf-8"))
            for config in model["configurations"]:
                targets = {t["name"]: t["jsonFile"] for t in config["targets"]}
                if "translate" in targets or "red_program" not in targets:
                    raise RuntimeError(f"Wrong targets: {sorted(targets)}")
                program = json.loads((reply / targets["red_program"]).read_text(encoding="utf-8"))
                units = {(source / entry["path"]).resolve() for entry in program["sources"]
                         if entry["path"].endswith(".cpp")}
                if units != {game / name for name in expected}:
                    raise RuntimeError("Unexpected C++ game source list")

        configure(failure="bank64.cpp")
        (game / "bank64.cpp").touch()
        configure()
        game = game.rename(base / "external C++")
        configure(f"-DRED_TRANSLATED_DIR={game}")
        configure("-DRED_ROM=not-a-file", failure="Two game sources selected")
        configure("-DRED_ROM=", "-DRED_REFERENCE_TESTS=ON", failure="Reference comparisons require")
        # A standalone archive contains no importer or Python tools.
        module.rename(base / module.name)
        game = game.rename(source / "translated")
        configure("-DRED_REFERENCE_TESTS=OFF", "-DRED_TRANSLATED_DIR=")
        print("Verified 66 C++ units, local and external paths, missing input and conflicting options.")


if __name__ == "__main__":
    verify(*sys.argv[1:])
