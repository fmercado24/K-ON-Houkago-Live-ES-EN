"""recomplauncher.json (docs/RECOMPLAUNCHER.md) agrees with the packages and the code it names."""
import importlib.util
import json
from pathlib import Path
import re
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
sys.path.insert(0, str(TOOLS))


def load(name):
    spec = importlib.util.spec_from_file_location(name, TOOLS / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


release = load("make_release")
release_linux = load("make_release_linux")
MANIFEST = json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))
SOURCES = {name: (ROOT / "src" / name).read_text(encoding="utf-8")
           for name in ("launcher.cpp", "launcher_linux.cpp", "native_prepare.hpp", "recomplauncher.hpp",
                        "boot_probe.cpp", "content_mount.hpp", "native_mods.hpp", "native_files.hpp")}


def paths(manifest):
    """Every path the file gives: done, saves, config files and folders."""
    found = list(manifest["prepare"]["done"]) + list(manifest["saves"])
    for config in manifest["config"]:
        found += [place["path"] for place in config["file"]]
    for places in manifest["folders"].values():
        found += [place["path"] for place in places]
    return found


class RecompLauncherManifestTest(unittest.TestCase):
    def test_programs_are_the_packages_launchers(self):
        programs = [f"{release.NAME}.exe", "kon-launcher"]
        self.assertEqual(MANIFEST["start"]["program"], programs)
        self.assertEqual(MANIFEST["prepare"]["program"], programs)
        self.assertIn("kon-launcher", release_linux.TOP_LEVEL)

    def test_both_launchers_take_the_options(self):
        self.assertEqual(MANIFEST["start"]["args"], ["--play"])
        # keeps_copy: the copy is one argument, left out when the copy is gone.
        self.assertTrue(MANIFEST["prepare"]["keeps_copy"])
        # An optional input: flag and path in one argument, left out when not chosen.
        self.assertEqual(MANIFEST["prepare"]["args"], ["--prepare", "--game={input:game}", "--ps3-disc={input:ps3}"])
        ps3 = next(item for item in MANIFEST["inputs"] if item["id"] == "ps3")
        self.assertTrue(ps3["optional"])
        for name in ("launcher.cpp", "launcher_linux.cpp"):
            with self.subTest(launcher=name):
                for option in ("--prepare", "--play", "--game=", "--ps3-disc="):
                    self.assertIn(f'"{option}"', SOURCES[name])

    def test_paths_stay_in_the_installation(self):
        for path in paths(MANIFEST):
            with self.subTest(path=path):
                self.assertRegex(path, r"^\{install\}/[^{}\\]+$")
                self.assertNotIn("..", path.split("/"))

    def test_done_is_the_marker_the_setup_writes(self):
        self.assertEqual(MANIFEST["prepare"]["done"], ["{install}/recomp_cache/prepared.txt"])
        self.assertIn('"prepared.txt"', SOURCES["native_prepare.hpp"])

    def test_not_prepared_code_has_a_message(self):
        code = re.search(r"kNotPreparedExit = (\d+);", SOURCES["recomplauncher.hpp"]).group(1)
        self.assertIn(code, MANIFEST["exit_codes"])
        self.assertNotEqual(MANIFEST["exit_codes"][code], "ok")
        restart = re.search(r"kGameRestartExit = (\d+);", SOURCES["recomplauncher.hpp"]).group(1)
        self.assertNotIn(restart, MANIFEST["exit_codes"])

    def test_settings_write_keys_the_game_reads(self):
        game = SOURCES["boot_probe.cpp"] + SOURCES["content_mount.hpp"]
        for setting in MANIFEST["settings"]:
            keys = set(setting.get("defaults", {}))
            for choice in setting["choices"]:
                keys |= set(choice["set"])
            for key in keys:
                with self.subTest(setting=setting["id"], key=key):
                    read = f'"{key}"' in game or (key == "ui_language" and "kUiLanguageKey" in game)
                    self.assertTrue(read, key)

    def test_game_languages_are_the_ones_the_game_knows(self):
        languages = {choice["set"]["language"] for choice in MANIFEST["settings"][0]["choices"]}
        self.assertEqual(languages, {"ja", "en"} | {p.name for p in (ROOT / "translation").iterdir()
                                                    if (p / "kks.json").is_file() and p.name != "ja"})

    def test_saves_and_mods_folders_are_the_games(self):
        self.assertIn('"userdata/ms0"', SOURCES["native_files.hpp"])
        self.assertEqual(MANIFEST["saves"], ["{install}/userdata/ms0/PSP/SAVEDATA"])
        self.assertIn('root/"mods"', SOURCES["native_mods.hpp"])

    def test_windows_package_keeps_the_file_on_top(self):
        with tempfile.TemporaryDirectory() as temp:
            package = Path(temp) / release.NAME
            (package / "config").mkdir(parents=True)
            (package / f"{release.NAME}.exe").write_bytes(b"exe")
            (package / "manifest.json").write_text(json.dumps({"version": "1", "toolchain": "dev"}))
            (package / "recomplauncher.json").write_text("{}")
            release.check_output(package)

    def test_linux_package_keeps_the_file_on_top(self):
        self.assertIn("recomplauncher.json", release_linux.TOP_LEVEL)
        with tempfile.TemporaryDirectory() as temp:
            package = Path(temp) / release.NAME
            (package / "config").mkdir(parents=True)
            (package / "kon-launcher").write_bytes(b"elf")
            (package / "recomplauncher.json").write_text("{}")
            release_linux.check_output(package)


if __name__ == "__main__":
    unittest.main()
