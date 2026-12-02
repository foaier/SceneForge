"""使用已有的独立解析/输出库核对基础 FDX 交换；不安装或启动编辑器。"""
import hashlib
import json
import pathlib
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

probe, fixture, library, output_root = map(pathlib.Path, sys.argv[1:])
sys.path.insert(0, str(library))
from screenplay_tools.fdx.parser import Parser
from screenplay_tools.fdx.writer import Writer

run = pathlib.Path(tempfile.mkdtemp(prefix="interop-", dir=output_root))
native = run / "native.fdx"
report = json.loads(subprocess.check_output([str(probe), "--convert", str(fixture), str(native)]))
root = ET.parse(fixture).getroot()
mapping = {"Scene Heading": "scene_heading", "Action": "action", "Character": "character",
           "Dialogue": "dialogue", "Parenthetical": "parenthetical", "Transition": "transition"}
expected = [{"type": mapping[p.attrib["Type"]], "text": "".join(t.text or "" for t in p.findall("Text")).replace("\u2028", "\n")}
            for p in root.find("Content").findall("Paragraph") if p.attrib.get("Type") in mapping and p.findall("Text")]
actual = [{"type": p["type"], "text": p["text"]} for p in report["blocks"] if p["included"]]
assert actual == expected, "原始样例正文或类型丢失"
assert any(not p["included"] and "SceneProperties" in p["notice"] for p in report["blocks"])
assert any(not p["included"] and "TitlePage" in p["notice"] for p in report["blocks"])
assert any("原场号" in p["notice"] for p in report["blocks"])
independent = run / "independent.fdx"
independent.write_text(Writer().write(Parser().parse(native.read_text(encoding="utf-8"))), encoding="utf-8")
roundtrip = json.loads(subprocess.check_output([str(probe), str(independent)]))
assert actual == roundtrip, "独立解析/输出往返丢失正文或语义类型"
summary = {"fixtureSha256": hashlib.sha256(fixture.read_bytes()).hexdigest(),
           "rootVersion": root.attrib["Version"], "bodyParagraphs": len(actual),
           "excludedExtensions": sum(not p["included"] for p in report["blocks"]),
           "roundtrip": "native -> screenplay-tools Python -> native",
           "editorGuiValidated": False}
(run / "evidence.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
print(json.dumps(summary, ensure_ascii=False))
print(run)
