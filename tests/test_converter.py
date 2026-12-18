"""End-to-end tests for a compiled executable, using the archived dataset."""
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
EXE = Path(sys.argv.pop(1) if len(sys.argv) > 1 else ROOT / "log_converter").resolve()


class ConverterTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.work = Path(self.tmp.name)
        self.config = {"dataFileName": str(ROOT / "data/logdata.dat"),
                       "keyStart": 0, "keyEnd": 6, "order": "ASC"}
        self.write_config()

    def tearDown(self):
        self.tmp.cleanup()

    def write_config(self):
        (self.work / "setupParams.json").write_text(json.dumps(self.config))

    def run_tool(self, *args, ok=True):
        result = subprocess.run([str(EXE), *map(str, args)], cwd=self.work,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode == 0, ok, result.stdout + result.stderr)
        return result

    def test_original_bit_roundtrip_all_delimiters_and_endings(self):
        original = (ROOT / "data/logdata.dat").read_bytes().split()
        with (ROOT / "data/recovered_smartlogs.csv").open(encoding="utf-8", newline="") as f:
            rows = list(csv.reader(f))
        for sep, sep_id in [(",",1), ("\t",2), (";",3)]:
            for ending, os_id in [("\r\n",1), ("\n",2), ("\r",3)]:
                with self.subTest(separator=sep_id, ending=os_id):
                    source = self.work / "input.csv"
                    source.write_bytes((ending.join(sep.join(row) for row in rows)+ending).encode())
                    output = self.work / "output.dat"
                    self.run_tool(source, output, 1, "-separator", sep_id, "-opsys", os_id)
                    self.assertEqual(output.read_bytes().split(), original)
                    self.assertEqual(output.read_bytes().count(ending.encode()), 50)

    def test_sort_and_schema(self):
        with (ROOT / "data/recovered_smartlogs.csv").open(encoding="utf-8") as f:
            records = list(csv.DictReader(f))
        for order in ("ASC", "DESC"):
            self.config["order"] = order
            self.write_config()
            output = self.work / "output.xml"
            self.run_tool("-", output, 2)
            entries = ET.parse(output).getroot().findall("entry")
            self.assertEqual(len(entries), 50)
            self.assertEqual([e.findtext("device/device_id") for e in entries],
                             sorted([r["device_id"] for r in records], reverse=order=="DESC"))
            self.assertEqual([e.attrib["id"] for e in entries], [str(i) for i in range(1,51)])
            self.run_tool(output, ROOT / "schema/smartlogs.xsd", 3)

    def test_invalid_inputs(self):
        self.config["keyEnd"] = 105
        self.write_config()
        self.run_tool("-", self.work / "out.xml", 2, ok=False)
        bad_xml = self.work / "bad.xml"
        bad_xml.write_text("<smartlogs/>")
        self.run_tool(bad_xml, ROOT / "schema/smartlogs.xsd", 3, ok=False)
        bad_csv = self.work / "bad.csv"
        bad_csv.write_text("header\nABC1234,,15,101,,,LOW,90,v1.0.0,0\n")
        self.run_tool(bad_csv, self.work / "bad.dat", 1, ok=False)
        self.run_tool("-h")

    def test_zero_and_xml_escaping(self):
        source = self.work / "input.csv"
        source.write_text("header\nABC1234,2025-03-01T14:25:00,0,0,,Room A & B,LOW,0,v1.0.0,0\n")
        bits = self.work / "output.dat"
        output = self.work / "output.xml"
        self.run_tool(source, bits, 1)
        self.run_tool(bits, output, 2)
        entry = ET.parse(output).getroot().find("entry")
        self.assertEqual(entry.findtext("device/location"), "Room A & B")
        self.assertEqual(entry.findtext("metrics/temperature"), "0")
        self.assertEqual(entry.findtext("metrics/humidity"), "0")
        self.assertEqual(entry.findtext("event_code"), "0")
        self.run_tool(output, ROOT / "schema/smartlogs.xsd", 3)


if __name__ == "__main__":
    unittest.main()
