param(
    [string]$OutputPath = (Join-Path $PSScriptRoot 'fixtures/docx/representative.docx')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$outputFullPath = [System.IO.Path]::GetFullPath($OutputPath)
$outputDirectory = [System.IO.Path]::GetDirectoryName($outputFullPath)
[System.IO.Directory]::CreateDirectory($outputDirectory) | Out-Null

$parts = [ordered]@{
    '[Content_Types].xml' = @'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml" />
  <Default Extension="xml" ContentType="application/xml" />
  <Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml" />
  <Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml" />
  <Override PartName="/word/header1.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.header+xml" />
  <Override PartName="/word/footer1.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml" />
  <Override PartName="/docProps/core.xml" ContentType="application/vnd.openxmlformats-package.core-properties+xml" />
</Types>
'@
    '_rels/.rels' = @'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml" />
  <Relationship Id="rId2" Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties" Target="docProps/core.xml" />
</Relationships>
'@
    'word/_rels/document.xml.rels' = @'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml" />
  <Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/header" Target="header1.xml" />
  <Relationship Id="rId3" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer" Target="footer1.xml" />
  <Relationship Id="rId4" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink" Target="https://example.invalid/source-note" TargetMode="External" />
</Relationships>
'@
    'word/document.xml' = @'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">
  <w:body>
    <w:p><w:pPr><w:pStyle w:val="Title" /></w:pPr><w:r><w:t>The Last Reel</w:t></w:r></w:p>
    <w:p><w:pPr><w:pStyle w:val="Subtitle" /></w:pPr><w:r><w:t>Complex screenplay import sample</w:t></w:r></w:p>
    <w:p><w:pPr><w:pStyle w:val="SceneHeading" /></w:pPr><w:r><w:t>INT. OLD THEATRE - NIGHT</w:t></w:r></w:p>
    <w:p><w:pPr><w:pStyle w:val="Action" /></w:pPr><w:r><w:t>Dust floats through a narrow beam of light. 玛雅找到最后一卷胶片。</w:t></w:r></w:p>
    <w:tbl>
      <w:tblPr><w:tblStyle w:val="TableGrid" /><w:tblW w:w="0" w:type="auto" /></w:tblPr>
      <w:tblGrid><w:gridCol w:w="2200" /><w:gridCol w:w="5200" /></w:tblGrid>
      <w:tr><w:trPr><w:tblHeader /></w:trPr>
        <w:tc><w:p><w:r><w:t>Character</w:t></w:r></w:p></w:tc>
        <w:tc><w:p><w:r><w:t>Continuity note</w:t></w:r></w:p></w:tc>
      </w:tr>
      <w:tr>
        <w:tc><w:p><w:r><w:t>MAYA</w:t></w:r></w:p></w:tc>
        <w:tc><w:p><w:r><w:t>Her left hand is dusty in this scene.</w:t></w:r></w:p></w:tc>
      </w:tr>
    </w:tbl>
    <w:p><w:pPr><w:pStyle w:val="Character" /></w:pPr><w:r><w:t>MAYA</w:t></w:r></w:p>
    <w:p><w:pPr><w:pStyle w:val="Dialogue" /></w:pPr><w:r><w:t>The last reel is still here.</w:t></w:r></w:p>
    <w:p><w:pPr><w:pStyle w:val="Character" /></w:pPr><w:r><w:t>LEO</w:t></w:r></w:p>
    <w:p><w:pPr><w:pStyle w:val="Dialogue" /></w:pPr><w:r><w:t>Then we watch it together.</w:t></w:r></w:p>
    <w:p><w:r><w:br w:type="page" /></w:r></w:p>
    <w:p><w:pPr><w:pStyle w:val="SceneHeading" /></w:pPr><w:r><w:t>INT. PROJECTION ROOM - CONTINUOUS</w:t></w:r></w:p>
    <w:p><w:r><w:t>Revision example: </w:t></w:r><w:ins w:id="1" w:author="SceneForge sample" w:date="2026-11-28T00:00:00Z"><w:r><w:t>the projector starts</w:t></w:r></w:ins><w:del w:id="2" w:author="SceneForge sample" w:date="2026-11-28T00:00:00Z"><w:r><w:delText>the projector wakes</w:delText></w:r></w:del><w:r><w:t>.</w:t></w:r></w:p>
    <w:p><w:hyperlink r:id="rId4"><w:r><w:rPr><w:rStyle w:val="Hyperlink" /></w:rPr><w:t>External source note</w:t></w:r></w:hyperlink></w:p>
    <w:sectPr>
      <w:headerReference w:type="default" r:id="rId2" />
      <w:footerReference w:type="default" r:id="rId3" />
      <w:pgSz w:w="11906" w:h="16838" />
      <w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440" w:header="720" w:footer="720" w:gutter="0" />
      <w:cols w:num="2" w:space="720" />
    </w:sectPr>
  </w:body>
</w:document>
'@
    'word/styles.xml' = @'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal" /><w:rPr><w:rFonts w:ascii="Arial" w:eastAsia="Microsoft YaHei" /><w:lang w:val="en-US" w:eastAsia="zh-CN" /></w:rPr></w:style>
  <w:style w:type="paragraph" w:styleId="Title"><w:name w:val="Title" /><w:basedOn w:val="Normal" /><w:rPr><w:b /><w:sz w:val="36" /></w:rPr></w:style>
  <w:style w:type="paragraph" w:styleId="Subtitle"><w:name w:val="Subtitle" /><w:basedOn w:val="Normal" /></w:style>
  <w:style w:type="paragraph" w:styleId="SceneHeading"><w:name w:val="Scene Heading" /><w:basedOn w:val="Normal" /><w:pPr><w:outlineLvl w:val="0" /></w:pPr><w:rPr><w:b /></w:rPr></w:style>
  <w:style w:type="paragraph" w:styleId="Action"><w:name w:val="Action" /><w:basedOn w:val="Normal" /></w:style>
  <w:style w:type="paragraph" w:styleId="Character"><w:name w:val="Character" /><w:basedOn w:val="Normal" /><w:jc w:val="center" /></w:style>
  <w:style w:type="paragraph" w:styleId="Dialogue"><w:name w:val="Dialogue" /><w:basedOn w:val="Normal" /><w:ind w:left="1800" w:right="1800" /></w:style>
</w:styles>
'@
    'word/header1.xml' = @'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:hdr xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:p><w:pPr><w:jc w:val="right" /></w:pPr><w:r><w:t>The Last Reel | Draft</w:t></w:r></w:p></w:hdr>
'@
    'word/footer1.xml' = @'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:ftr xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:p><w:pPr><w:jc w:val="center" /></w:pPr><w:r><w:t>SceneForge sample • page field omitted</w:t></w:r></w:p></w:ftr>
'@
    'docProps/core.xml' = @'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<cp:coreProperties xmlns:cp="http://schemas.openxmlformats.org/package/2006/metadata/core-properties" xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>The Last Reel</dc:title><dc:creator>SceneForge sample</dc:creator></cp:coreProperties>
'@
}

$fileStream = [System.IO.File]::Open($outputFullPath, [System.IO.FileMode]::Create, [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None)
try {
    $archive = [System.IO.Compression.ZipArchive]::new($fileStream, [System.IO.Compression.ZipArchiveMode]::Create, $false)
    try {
        foreach ($entry in $parts.GetEnumerator()) {
            $zipEntry = $archive.CreateEntry($entry.Key, [System.IO.Compression.CompressionLevel]::Optimal)
            $entryStream = $zipEntry.Open()
            try {
                $bytes = [System.Text.UTF8Encoding]::new($false).GetBytes($entry.Value)
                $entryStream.Write($bytes, 0, $bytes.Length)
            }
            finally {
                $entryStream.Dispose()
            }
        }
    }
    finally {
        $archive.Dispose()
    }
}
finally {
    $fileStream.Dispose()
}

# 逐个解析文档部件，确保样例的 ZIP 包和 XML 至少结构完整。
$readStream = [System.IO.File]::OpenRead($outputFullPath)
try {
    $archive = [System.IO.Compression.ZipArchive]::new($readStream, [System.IO.Compression.ZipArchiveMode]::Read, $false)
    try {
        foreach ($entry in $archive.Entries | Where-Object { $_.FullName.EndsWith('.xml') -or $_.FullName.EndsWith('.rels') }) {
            $reader = [System.IO.StreamReader]::new($entry.Open(), [System.Text.Encoding]::UTF8)
            try {
                $document = [System.Xml.XmlDocument]::new()
                $document.LoadXml($reader.ReadToEnd())
            }
            finally {
                $reader.Dispose()
            }
        }
        if (-not ($archive.Entries | Where-Object FullName -eq 'word/document.xml')) {
            throw 'DOCX package is missing word/document.xml.'
        }
        "DOCX 样例已生成并通过 ZIP/XML 结构检查: $outputFullPath"
        "包内部件数: $($archive.Entries.Count)"
    }
    finally {
        $archive.Dispose()
    }
}
finally {
    $readStream.Dispose()
}
