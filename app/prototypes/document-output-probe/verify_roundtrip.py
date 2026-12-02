"""核对输出原型经 LibreOffice 往返后的正文；仅用于验证，不是产品依赖。"""

import argparse
import json
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

from pypdf import PdfReader


WORD = "{http://schemas.openxmlformats.org/wordprocessingml/2006/main}"


def paragraphs(path: Path) -> list[str]:
    with zipfile.ZipFile(path) as archive:
        document = ET.fromstring(archive.read("word/document.xml"))
    result = []
    for paragraph in document.findall(f"{WORD}body/{WORD}p"):
        pieces = []
        for node in paragraph.iter():
            if node.tag == f"{WORD}t":
                pieces.append(node.text or "")
            elif node.tag == f"{WORD}tab":
                pieces.append("\t")
            elif node.tag == f"{WORD}br" and node.get(f"{WORD}type", "textWrapping") == "textWrapping":
                # Writer 可把段前分页改为前一段中的分页符；分页不是正文换行。
                pieces.append("\n")
        result.append("".join(pieces))
    return result


def verify(samples: Path, converted: Path) -> list[dict]:
    results = []
    for template in ("short_drama", "screenplay", "plain"):
        expected = paragraphs(samples / f"{template}.docx")
        actual = paragraphs(converted / "docx" / f"{template}.docx")
        if len(expected) != 209 or actual != expected:
            raise ValueError(f"{template}: DOCX 正文往返不一致")
        reader = PdfReader(converted / "pdf" / f"{template}.pdf")
        text = "\n".join(page.extract_text() or "" for page in reader.pages)
        previous = -1
        for index in range(200):
            anchor = f"Anchor_{index:03}"
            position = text.find(anchor)
            if text.count(anchor) != 1 or position <= previous:
                raise ValueError(f"{template}: PDF 标记丢失、重复或乱序：{anchor}")
            previous = position
        for expected_text in ("林舟", "LastAnchor", "第二行仍需保留", "<标签> &"):
            if expected_text not in text:
                raise ValueError(f"{template}: PDF 丢失文字：{expected_text}")
        results.append({"template": template, "docx_paragraphs": len(actual),
                        "libreoffice_pdf_pages": len(reader.pages), "anchors": 200,
                        "roundtrip_equal": True})
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("samples", type=Path)
    parser.add_argument("converted", type=Path)
    arguments = parser.parse_args()
    print(json.dumps(verify(arguments.samples, arguments.converted), ensure_ascii=False, indent=2))
