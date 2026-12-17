"""port/modsdk/obm.lua must declare every function, event and constant the Lua runtime registers."""

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
BINDINGS = sorted((ROOT / "port/engine/mods/_sdl").glob("modlua*.cpp"))
TYPES = ROOT / "port/modsdk/obm.lua"


def registration_tables(text):
    tables = {}
    for match in re.finditer(r"luaL_Reg\s+(\w+)\[\]\s*=\s*\{(.*?)\}\s*;", text, re.S):
        tables[match.group(1)] = re.findall(r'\{\s*"(\w+)"\s*,\s*\w+\s*\}', match.group(2))
    header = (BINDINGS[0].parent / "lua/bindings.h").read_text(encoding="utf-8")
    macros = dict(re.findall(r"^#define OBM_REG_(\w+) (.*)$", header, re.M))
    for table, macro in re.findall(r"luaL_Reg\s+(\w+)\[\]\s*=\s*OBM_REG_(\w+);", text):
        tables[table] = re.findall(r'\{ "(\w+)", \w+ \}', macros[macro])
    return tables


def registered_functions():
    texts = [path.read_text(encoding="utf-8") for path in BINDINGS]
    tables = {}
    for text in texts:
        tables.update(registration_tables(text))
    names = set()
    for text in texts:
        for namespace, table in re.findall(r'ModLuaAddNamespace\(L,\s*"(\w+)",\s*(\w+)\)', text):
            names.update(f"obm.{namespace}.{name}" for name in tables[table])
        for table in re.findall(r"luaL_setfuncs\(L,\s*(s_\w+),\s*0\)", text):
            names.update(f"obm.{name}" for name in tables[table])
    for namespace, table in (("mission", "missionFunctions"), ("interactions", "interactionFunctions")):
        names.update(f"obm.{namespace}.{name}" for name in tables[table])
    standard = "\n".join(p.read_text(encoding="utf-8") for p in (BINDINGS[0].parent / "lua").glob("*.lua"))
    names.update(re.findall(r"^ *function (obm(?:\.\w+)+)\(", standard, re.M))
    return names


def fired_events():
    return {name for path in BINDINGS for name in re.findall(r'FireEvent\("(\w+)"', path.read_text(encoding="utf-8"))}


def declared_functions(text):
    # The log namespace also implements the original callable API.
    return ({"obm.log"} if "obm.log = {}" in text else set()) | set(re.findall(r"^function (obm(?:\.\w+)+)\(", text, re.M))


def declared_events(text):
    alias = re.search(r"^---@alias obm\.Event\n((?:---\| .*\n)+)", text, re.M).group(1)
    return set(re.findall(r'"([\w*]+)"', alias))


def overloaded_events(text):
    return set(re.findall(r'^---@overload fun\(event: "([\w*]+)"', text, re.M))


class LuaTypeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = TYPES.read_text(encoding="utf-8")

    def test_every_registered_function_is_declared(self):
        self.assertEqual(sorted(registered_functions() - declared_functions(self.text)), [])

    def test_every_declared_function_is_registered(self):
        self.assertEqual(sorted(declared_functions(self.text) - registered_functions()), [])

    def test_every_fired_event_is_declared_with_its_callback(self):
        self.assertEqual(declared_events(self.text), fired_events() | {"*"})
        for name in ("obm.on", "obm.once"):
            block = self.text.split(f"function {name}(", 1)[0].split("\n\n")[-1]
            self.assertEqual(overloaded_events(block), fired_events() | {"*"})

    def test_method_contracts(self):
        library = (BINDINGS[0].parent / "modluamissionlibrary.cpp").read_text(encoding="utf-8")
        self.assertEqual(set(registration_tables(library)["methods"]),
                         set(re.findall(r"^function Mission:(\w+)\(", self.text, re.M)))
        standard = (BINDINGS[0].parent / "lua/standard.lua").read_text(encoding="utf-8")
        self.assertEqual(set(re.findall(r"^function Vec:(\w+)\(", standard, re.M)),
                         set(re.findall(r"^function Vec:(\w+)\(", self.text, re.M)))

    def test_generated_reference(self):
        import subprocess
        import sys
        subprocess.run([sys.executable, str(ROOT / "tools/port/lua_api.py"), "--check"], check=True)

    def test_standalone_fields_and_optional_arguments(self):
        for cls, fields in {"LevelInfo": ("world? string", "base_scene? string"),
                            "AiState": ("locked boolean", "routine_ready? boolean"),
                            "AnimOptions": ("anchor? boolean",)}.items():
            body = self.text.split(f"---@class obm.{cls}\n", 1)[1].split("\n\n", 1)[0]
            for field in fields:
                self.assertIn("---@field " + field, body)
        self.assertIn("function obm.task.run(fn, ...) end", self.text)
        self.assertIn("function obm.ai.release(ref, name, sequence, unlock) end", self.text)

    def test_generated_index_keeps_structured_and_multiple_results(self):
        index = (ROOT / "docs/modding/functions.md").read_text(encoding="utf-8")
        self.assertIn("obm.dev.log(opts?)` | `{ lines: table[], next: integer }`", index)
        self.assertIn("Vec:unpack()` | `number`, `number`, `number`", index)

    def test_constants_and_the_api_table_are_declared(self):
        self.assertIn('obm.scripts.BLOCK = "__OBM_BLOCK__"', self.text)
        self.assertIn("__OBM_BLOCK__", (ROOT / "port/engine/mods/_sdl/modluascripts.cpp").read_text(encoding="utf-8"))
        self.assertRegex(self.text, r"---@type table<string, fun\(.*>\nobm\.api = \{\}\n")

    def test_nested_options_and_callback_schemas(self):
        contract = (BINDINGS[0].parent / "lua/contract.lua").read_text(encoding="utf-8")
        self.assertNotRegex(contract, r'(?:def|opts|options|config|cues)\??:any\b')
        self.assertIn('["obm.TriggerOptions"]', contract)
        self.assertIn('["on_enter?"]="callback2"', contract)
        self.assertIn('["obm.Encounter"]', contract)
        self.assertIn('["obm.MapOptions"]', contract)
        self.assertIn('["obm.DoorAction"]', contract)
        self.assertNotRegex(self.text, r"---@param (?:def|opts|options|config|cues)\?? table(?:\[\])?\n")

    def test_every_function_documents_its_parameters(self):
        lines = self.text.splitlines()
        for index, line in enumerate(lines):
            match = re.match(r"function ([\w.:]+)\((.*)\) end$", line)
            if not match or not match.group(2):
                continue
            documented = set()
            cursor = index - 1
            while cursor >= 0 and lines[cursor].startswith("---"):
                param = re.match(r"---@param (\w+|\.\.\.)\??", lines[cursor])
                if param:
                    documented.add(param.group(1))
                cursor -= 1
            with self.subTest(function=match.group(1)):
                self.assertEqual(documented, {name.strip() for name in match.group(2).split(",")})


if __name__ == "__main__":
    unittest.main()
