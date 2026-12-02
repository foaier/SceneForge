"""从原创 DOCX 派生容器和 XML 边界样例；仅使用 Python 标准库。"""

import argparse
import struct
import warnings
from pathlib import Path
from zipfile import ZIP_BZIP2, ZIP_DEFLATED, ZIP_STORED, ZipFile, ZipInfo


def write_package(path, parts, compression=ZIP_STORED, extra=None):
    with ZipFile(path, "w", compression=compression) as archive:
        for name, data in parts.items():
            archive.writestr(name, data)
        if extra is not None:
            archive.writestr(*extra)


def patch_first_entry(path, *, encrypted=False, corrupt=False):
    data = bytearray(path.read_bytes())
    central = data.index(b"PK\x01\x02")
    if encrypted:
        # 同时修改本地头和目录标志，用于验证明确拒绝加密声明；不模拟有效加密算法。
        for offset in (6, central + 8):
            flags = struct.unpack_from("<H", data, offset)[0]
            struct.pack_into("<H", data, offset, flags | 1)
    if corrupt:
        name_length, extra_length = struct.unpack_from("<HH", data, 26)
        data[30 + name_length + extra_length] ^= 1
    path.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with ZipFile(args.fixture) as archive:
        parts = {name: archive.read(name) for name in archive.namelist()}
    main_name = "word/document.xml"

    write_package(args.output / "stored.docx", parts)
    write_package(args.output / "deflated.docx", parts, ZIP_DEFLATED)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", UserWarning)
        write_package(args.output / "duplicate.docx", parts, extra=(main_name, parts[main_name]))
    write_package(args.output / "case-duplicate.docx", parts,
                  extra=("WORD/DOCUMENT.XML", parts[main_name]))
    for filename, name in [("traversal", "../outside.xml"), ("absolute", "/outside.xml"),
                           ("backslash", "word\\outside.xml"), ("encoded", "%2e%2e/outside.xml")]:
        # Windows 的 ZipInfo 构造函数会把反斜杠规范化，显式恢复待验证的原始名称。
        entry = ZipInfo("placeholder")
        entry.filename = name
        entry.orig_filename = name
        write_package(args.output / f"{filename}.docx", parts, extra=(entry, b"x"))
    symlink = ZipInfo("word/link.xml")
    symlink.create_system = 3
    symlink.external_attr = 0o120777 << 16
    write_package(args.output / "symlink.docx", parts, extra=(symlink, b"../document.xml"))
    write_package(args.output / "ratio.docx", parts, ZIP_DEFLATED,
                  extra=("large.txt", b"A" * 100000))
    write_package(args.output / "bzip2.docx", parts, ZIP_BZIP2)
    for name, option in [("encrypted-flag", {"encrypted": True}), ("crc", {"corrupt": True})]:
        path = args.output / f"{name}.docx"
        write_package(path, parts)
        patch_first_entry(path, **option)
    (args.output / "truncated.docx").write_bytes(args.fixture.read_bytes()[:80])

    def replace(filename, part, data):
        changed = dict(parts)
        changed[part] = data
        write_package(args.output / filename, changed)

    root = parts["_rels/.rels"]
    content = parts[main_name]
    replace("bad-xml.docx", main_name, b"<bad>")
    replace("dtd.docx", main_name,
            b'<!DOCTYPE document [<!ENTITY injected "not allowed">]>' + content[content.index(b"<w:document"):])
    replace("deep.docx", main_name, b"<x>" * 257 + b"</x>" * 257)
    replace("wrong-root.docx", main_name, b"<document/>")
    replace("no-body.docx", main_name,
            b'<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"/>')
    replace("missing-main.docx", "_rels/.rels", root.replace(b"word/document.xml", b"word/missing.xml"))
    replace("escaping-main.docx", "_rels/.rels", root.replace(b"word/document.xml", b"../document.xml"))
    replace("external-main.docx", "_rels/.rels",
            root.replace(b'Target="word/document.xml"', b'Target="https://example.invalid/document.xml" TargetMode="External"'))
    replace("duplicate-relation-id.docx", "_rels/.rels", root.replace(b'Id="rId2"', b'Id="rId1"'))
    office_relationship = root[root.index(b'  <Relationship Id="rId1"'):root.index(b'  <Relationship Id="rId2"')]
    replace("ambiguous-main.docx", "_rels/.rels", root.replace(
        b"</Relationships>", office_relationship.replace(b'Id="rId1"', b'Id="rId3"') + b"</Relationships>"))
    replace("macro-type.docx", "[Content_Types].xml",
            parts["[Content_Types].xml"].replace(
                b"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml",
                b"application/vnd.ms-word.document.macroEnabled.main+xml"))
    replace("prefix.docx", main_name,
            content.replace(b"xmlns:w=", b"xmlns:x=").replace(b"w:", b"x:"))
    replace("unknown.docx", main_name,
            content.replace(b"</w:body>", b"<w:unknownFeature/></w:body>"))
    # 有效主部件重命名，同时更新关系文件与内容类型，防止只按固定路径读取。
    relocated = dict(parts)
    relocated["word/story.xml"] = relocated.pop(main_name)
    relocated["word/_rels/story.xml.rels"] = relocated.pop("word/_rels/document.xml.rels")
    relocated["_rels/.rels"] = root.replace(b"word/document.xml", b"word/story.xml")
    relocated["[Content_Types].xml"] = parts["[Content_Types].xml"].replace(
        b"/word/document.xml", b"/word/story.xml")
    write_package(args.output / "relocated.docx", relocated)
    # OPC 用关系和内容类型确定正文；非 .xml 名称也必须执行同样的 XML 限额。
    for filename, data in [
        ("unusual-extension.docx", content),
        ("unusual-extension-dtd.docx",
         b'<!DOCTYPE document [<!ENTITY injected "not allowed">]>'
         + content[content.index(b"<w:document"):]),
        ("unusual-extension-deep.docx", b"<x>" * 257 + b"</x>" * 257),
    ]:
        changed = dict(relocated)
        del changed["word/story.xml"]
        changed["word/story.data"] = data
        changed["word/_rels/story.data.rels"] = changed.pop("word/_rels/story.xml.rels")
        changed["_rels/.rels"] = root.replace(b"word/document.xml", b"word/story.data")
        changed["[Content_Types].xml"] = parts["[Content_Types].xml"].replace(
            b"/word/document.xml", b"/word/story.data")
        write_package(args.output / filename, changed)
    missing = dict(parts)
    del missing["word/header1.xml"]
    write_package(args.output / "missing-related.docx", missing)
    write_package(args.output / "not-docx.docx", {"arbitrary.txt": b"text"})
    print("DOCX boundary fixtures generated using the Python standard library.")


if __name__ == "__main__":
    main()
