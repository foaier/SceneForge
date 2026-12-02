// 使用独立 Fountain 解析器核对输出；只读输入，不属于产品依赖。
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const { Fountain, InlineLexer } = require(path.resolve(process.argv[2]));
const samples = path.resolve(process.argv[3]);
const expected = JSON.parse(fs.readFileSync(path.join(samples, 'expected.json'), 'utf8'));
const parsed = new Fountain().parse(fs.readFileSync(path.join(samples, 'roundtrip.fountain'), 'utf8'), true);
const kinds = new Set(['scene_heading', 'action', 'character', 'parenthetical', 'dialogue', 'transition']);
function displayedText(token) {
    return InlineLexer.reconstruct(token.text, token.type === 'action')
        .replace(/<br\s*\/?>/g, '\n').replace(/<[^>]+>/g, '')
        .replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"')
        .replace(/&#39;|&#x27;/g, "'").replace(/&amp;/g, '&');
}
const actual = parsed.tokens.filter(token => kinds.has(token.type)).map(token => ({ type: token.type, text: displayedText(token) }));
assert.deepEqual(actual, expected);
for (const anchor of ['Anchor01', 'Anchor02', 'Anchor03', 'Anchor04']) {
    assert.equal(parsed.html.script.split(anchor).length - 1, 1);
}
console.log(`fountain-js: ${actual.length} semantic paragraphs match; all anchors present exactly once.`);
