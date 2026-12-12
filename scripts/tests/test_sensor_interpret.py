import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
MAIN_DIR = ROOT / "main"
SENSORS_DIR = MAIN_DIR / "sensors"
TEST_SOURCE = ROOT / "scripts" / "tests" / "sensor_interpret_test.cc"


def builds_host_binaries(compiler):
    """The only compiler on some dev machines is the ESP cross toolchain, which
    compiles this code fine but cannot link something the host can run."""
    with tempfile.TemporaryDirectory() as directory:
        source = Path(directory) / "probe.cc"
        source.write_text("int main() { return 0; }\n", encoding="utf-8")
        binary = Path(directory) / "probe"
        try:
            subprocess.run(
                [compiler, "-std=c++17", str(source), "-o", str(binary)],
                check=True,
                capture_output=True,
                text=True,
            )
            return subprocess.run([str(binary)], capture_output=True).returncode == 0
        except (subprocess.CalledProcessError, OSError):
            return False


def find_cxx_compiler():
    candidates = [shutil.which("g++"), shutil.which("clang++")]

    espressif_tools = Path("C:/Espressif/tools")
    if espressif_tools.exists():
        candidates.extend(
            str(path)
            for path in sorted(espressif_tools.glob("esp-clang/*/esp-clang/bin/clang++.exe"))
        )

    for compiler in candidates:
        if compiler and builds_host_binaries(compiler):
            return compiler

    return None


class SensorInterpretHostTest(unittest.TestCase):
    """Host test for the ESP-IDF-free part of the Mhaibot sensor layer."""

    def test_sensor_interpret_compiles_and_runs(self):
        compiler = find_cxx_compiler()
        if compiler is None:
            self.skipTest("g++ or clang++ is required for the host sensor interpretation test")

        with tempfile.TemporaryDirectory() as directory:
            common_args = [
                compiler,
                "-std=c++17",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-I",
                str(SENSORS_DIR),
                "-I",
                str(MAIN_DIR),
            ]
            sources = [
                str(TEST_SOURCE),
                str(SENSORS_DIR / "sensor_interpret.cc"),
            ]
            output = Path(directory) / "sensor_interpret_test"
            command = common_args + sources + ["-o", str(output)]
            try:
                subprocess.run(command, check=True, cwd=ROOT, capture_output=True, text=True)
            except subprocess.CalledProcessError as error:
                output_text = f"{error.stdout}\n{error.stderr}"
                if "Application Control policy has blocked" in output_text:
                    self.skipTest("host compiler is blocked by local application control policy")
                self.fail(f"host compilation failed:\n{output_text}")

            result = subprocess.run([str(output)], capture_output=True, text=True)
            self.assertEqual(
                result.returncode,
                0,
                msg=f"host test failed:\n{result.stdout}\n{result.stderr}",
            )
            self.assertIn("all assertions passed", result.stdout)


if __name__ == "__main__":
    unittest.main()
