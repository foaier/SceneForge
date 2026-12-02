"""用标准库独立核对原创 FDX 输出；不代表编剧软件兼容性验收。"""

import json
from pathlib import Path
import sys
import xml.etree.ElementTree as ET


def verify(directory: Path) -> None:
    root = ET.parse(directory / "roundtrip.fdx").getroot()
    expected = json.loads((directory / "expected.json").read_text(encoding="utf-8"))
    types = {
        "Scene Heading": "scene_heading",
        "Action": "action",
        "Character": "character",
        "Parenthetical": "parenthetical",
        "Dialogue": "dialogue",
        "Transition": "transition",
    }
    if root.tag != "FinalDraft" or root.get("DocumentType") != "Script":
        raise ValueError("输出不是预期的 FDX 剧本根节点")
    contents = root.findall("Content")
    if len(contents) != 1:
        raise ValueError("输出应只有一个根级正文容器")
    actual = []
    for paragraph in contents[0]:
        if paragraph.tag != "Paragraph" or paragraph.get("Type") not in types:
            raise ValueError("原创基础样例出现意外类型")
        actual.append({
            "type": types[paragraph.get("Type")],
            "text": "".join(text.text or "" for text in paragraph.findall("Text")),
        })
    if actual != expected:
        raise ValueError("独立 XML 读取后的正文或类型与原创期望不一致")
    text = "\n".join(row["text"] for row in actual)
    if any(text.count(f"Anchor{index:02}") != 1 for index in range(1, 5)):
        raise ValueError("正文锚点重复或缺失")
    title = root.find("TitlePage/Content")
    if title is None or "末卷 The Last Reel" not in "".join(title.itertext()):
        raise ValueError("标题页缺失")
    print(f"XML 标准库对照通过：{len(actual)} 段正文类型/文字一致，4 个正文锚点各一次。")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("用法：python verify_xml.py <本轮 samples/run-XXXXXX 目录>")
    verify(Path(sys.argv[1]))
