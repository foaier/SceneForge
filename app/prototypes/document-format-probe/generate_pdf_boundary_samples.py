"""使用已有合成样例生成 PDFium 边界输入；只写入指定的原型输出目录。"""

import argparse
from pathlib import Path

from pypdf import PdfReader, PdfWriter


def write_unicode_pdf(path: Path) -> None:
    # 显式 ToUnicode 映射验证中文与补充平面字符；不依赖本机字体。
    cmap = b"""/CIDInit /ProcSet findresource begin
12 dict begin begincmap
/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def
/CMapName /ProbeUnicode def /CMapType 2 def
1 begincodespacerange <00> <FF> endcodespacerange
4 beginbfchar
<41> <955C>
<42> <9020>
<43> <D840DC00>
<44> <0000>
endbfchar
endcmap CMapName currentdict /CMap defineresource pop end end
"""
    content = b"BT /F1 16 Tf 54 750 Td (ABC) Tj ET\n"
    if path.stem == "unmapped":
        content = b"BT /F1 16 Tf 54 750 Td (D) Tj ET\n"

    def stream(data: bytes) -> bytes:
        return b"<< /Length " + str(len(data)).encode() + b" >>\nstream\n" + data + b"endstream"

    objects = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] "
        b"/Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>",
        b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /ToUnicode 6 0 R >>",
        stream(content),
        stream(cmap),
    ]
    data = bytearray(b"%PDF-1.4\n")
    offsets = []
    for number, body in enumerate(objects, 1):
        offsets.append(len(data))
        data.extend(f"{number} 0 obj\n".encode() + body + b"\nendobj\n")
    xref = len(data)
    data.extend(f"xref\n0 {len(objects) + 1}\n0000000000 65535 f \n".encode())
    for offset in offsets:
        data.extend(f"{offset:010} 00000 n \n".encode())
    data.extend(
        f"trailer\n<< /Size {len(objects) + 1} /Root 1 0 R >>\nstartxref\n{xref}\n%%EOF\n".encode()
    )
    path.write_bytes(data)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixtures", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    text = args.fixtures / "text-layer.pdf"
    scan = args.fixtures / "scan-image-only.pdf"

    mixed = PdfWriter()
    mixed.append(text)
    mixed.append(scan)
    mixed.write(args.output / "mixed.pdf")
    for name, password in [("encrypted.pdf", "probe-only"), ("owner-protected.pdf", "")]:
        encrypted = PdfWriter(clone_from=text)
        encrypted.encrypt(password, owner_password="probe-owner", algorithm="AES-256")
        encrypted.write(args.output / name)
    two_pages = PdfWriter()
    two_pages.append(text)
    two_pages.append(text)
    two_pages.write(args.output / "two-pages.pdf")
    empty = PdfWriter()
    empty.write(args.output / "no-pages.pdf")
    (args.output / "truncated.pdf").write_bytes(text.read_bytes()[:40])
    (args.output / "not-pdf.pdf").write_text("这不是 PDF。", encoding="utf-8")
    (args.output / "empty.pdf").write_bytes(b"")
    write_unicode_pdf(args.output / "unicode.pdf")
    write_unicode_pdf(args.output / "unmapped.pdf")
    # 再用独立解析器核对生成的页数；内容提取由 C++ 原型验收。
    assert len(PdfReader(args.output / "mixed.pdf").pages) == 2
    print("PDF boundary fixtures generated (pypdf; AES-256 requires cryptography).")


if __name__ == "__main__":
    main()
