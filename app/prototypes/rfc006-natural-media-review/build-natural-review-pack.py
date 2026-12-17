#!/usr/bin/env python3
"""Build a local, source-hash-pinned visual/audio review pack for RFC-006."""

from __future__ import annotations

import argparse
import csv
import hashlib
import html
import json
import subprocess
import sys
import wave
from datetime import datetime, timezone
from pathlib import Path


ROOT = Path(__file__).resolve().parents[3]
DEFAULT_VIDEO = ROOT / "app/build/external-media/tears_of_steel_review_cfr709.mp4"
DEFAULT_AUDIO = ROOT / "app/build/external-media/tears_of_steel_48k_pcm24.wav"
DEFAULT_LABELS = ROOT / "app/prototypes/rfc006-natural-media-review/natural-finding-label-template.csv"
DEFAULT_PRODUCT = ROOT / "app/build/external-media/natural-audio-findings-distributed-20261211.json"
DEFAULT_FRAME_AUDIT = ROOT / "app/build/external-media/rfc006-natural-finding-density-source-hash-20261211.json"
DEFAULT_OUTPUT = ROOT / "app/build/external-media/natural-review-pack-20261212"
EXPECTED_VIDEO_SHA256 = "f6cc309d0b14e3687d98c787abc111d814889b3920ea734e07cae376bb30866b"
EXPECTED_AUDIO_SHA256 = "8b8482ed217f251da8e6b03e9888e2fb8422a27f098f1ab8d324905626ecfc45"
EXPECTED_FRAMES = 17620
SAMPLE_COUNT_PER_VIDEO_FRAME = 2000
EXPECTED_STARTS = [0, 1600, 3200, 4800, 6400, 8000, 9600, 11200, 12800, 14400, 16000, 17572]
VIDEO_TRUTHS = [
    "truthNearBlack",
    "truthRepeatedFrame",
    "truthCameraJitter",
    "truthMotionBlur",
    "truthSubtitleOcclusion",
    "truthAspectMismatch",
]
AUDIO_TRUTHS = [
    "truthAudibleDistortion",
    "truthDialogueMasking",
    "truthUnintendedSilence",
    "truthAudibleNoise",
]


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def run(command: list[str]) -> str:
    completed = subprocess.run(command, cwd=ROOT, text=True, capture_output=True)
    if completed.returncode:
        raise RuntimeError(
            f"Command failed ({completed.returncode}): {subprocess.list2cmdline(command)}\n"
            f"{completed.stderr[-8000:]}"
        )
    return completed.stderr + completed.stdout


def find_ffmpeg(requested: str | None) -> Path:
    if requested:
        candidate = Path(requested).resolve()
    else:
        matches = sorted((ROOT / "app/build/media-deps").glob("ffmpeg-*/ffmpeg-*/bin/ffmpeg.exe"))
        if len(matches) != 1:
            raise RuntimeError(f"Expected one fixed FFmpeg under app/build/media-deps; found {len(matches)}")
        candidate = matches[0]
    if not candidate.is_file():
        raise RuntimeError(f"FFmpeg executable not found: {candidate}")
    return candidate


def load_rows(path: Path) -> tuple[list[str], list[dict[str, str]]]:
    with path.open("r", encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        if not reader.fieldnames:
            raise RuntimeError("Frame-label template has no header.")
        rows = list(reader)
        if len(rows) != 576:
            raise RuntimeError(f"Expected 576 sampled frame rows; found {len(rows)}")
        frames = [int(row["sourceFrame"]) for row in rows]
        expected = [start + offset for start in EXPECTED_STARTS for offset in range(48)]
        if frames != expected:
            raise RuntimeError("Frame-label rows do not match the twelve reviewed source windows.")
        if [row["sampleId"] for row in rows] != [f"{index + 1:02d}" for index in range(12) for _ in range(48)]:
            raise RuntimeError("Frame-label window identifiers do not match their source-frame coordinates.")
        return list(reader.fieldnames), rows


def load_audio_excerpts(path: Path) -> tuple[dict, list[dict]]:
    report = json.loads(path.read_text(encoding="utf-8"))
    excerpts = report.get("audioExcerpts", [])
    if len(excerpts) != len(EXPECTED_STARTS):
        raise RuntimeError(f"Expected 12 product audio windows; found {len(excerpts)}")
    for expected_start, excerpt in zip(EXPECTED_STARTS, excerpts):
        if int(excerpt["firstFrame"]) != expected_start or int(excerpt["endFrame"]) != expected_start + 48:
            raise RuntimeError("Product audio windows do not match the reviewed frame windows.")
        if (int(excerpt["firstSample"]) != expected_start * SAMPLE_COUNT_PER_VIDEO_FRAME
                or int(excerpt["endSample"]) != (expected_start + 48) * SAMPLE_COUNT_PER_VIDEO_FRAME):
            raise RuntimeError("Product audio window sample coordinates do not map to 24 fps frames.")
    return report, excerpts


def build_html(rows: list[dict[str, str]], excerpts: list[dict], video_hash: str, audio_hash: str) -> str:
    data = json.dumps(
        {"rows": rows, "excerpts": excerpts}, ensure_ascii=False, separators=(",", ":")
    ).replace("<", "\\u003c")
    escaped_hash = html.escape(video_hash)
    template = r'''<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>RFC-006 自然素材人工复核</title>
<style>
:root{font:15px/1.5 system-ui,"Microsoft YaHei",sans-serif;color:#182230;background:#f4f6f8}
body{margin:0}header{position:sticky;top:0;z-index:2;background:#fff;border-bottom:1px solid #ccd4dd;padding:14px 22px;box-shadow:0 2px 8px #14202b12}
h1{font-size:21px;margin:0 0 6px}p{margin:5px 0}.notice{max-width:1100px;color:#364152}.toolbar{display:flex;gap:10px;align-items:center;flex-wrap:wrap;margin-top:10px}
button,.button{border:1px solid #708090;border-radius:5px;background:white;padding:7px 12px;cursor:pointer;color:#182230}button:hover{background:#eaf1f8}
#progress{font-weight:650}main{max-width:1440px;margin:18px auto;padding:0 18px}details.sample{background:#fff;border:1px solid #d2d9e0;border-radius:8px;margin:12px 0;overflow:hidden}
summary{cursor:pointer;padding:12px 16px;font-weight:650;background:#edf2f6}.sample-body{padding:12px}.sample-note{padding:8px 10px;background:#fff8df;border:1px solid #f0d989;border-radius:5px;margin:8px 0}
.audio-box{display:grid;grid-template-columns:minmax(280px,1.5fr) minmax(220px,1fr);gap:10px;align-items:start;border:1px solid #d5dde5;padding:10px;border-radius:6px;background:#fafbfc}.audio-box strong,.audio-box .metrics{grid-column:1/-1}.audio-box video,.audio-box audio{width:100%}.metrics{font:13px/1.5 ui-monospace,Consolas,monospace;color:#465466}
.audio-labels,.labels{display:grid;grid-template-columns:repeat(auto-fit,minmax(195px,1fr));gap:8px;margin-top:10px}.frame-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(280px,1fr));gap:12px;margin-top:12px}
article.frame{border:1px solid #d5dde5;border-radius:6px;padding:8px;background:#fff;min-width:0}.frame img{display:block;width:100%;height:auto;background:#111;cursor:zoom-in}.frame h3{font-size:15px;margin:6px 0 3px}.cue{font-size:12px;color:#8a3a08;min-height:1.5em}.machine{font-size:12px;color:#596778}
label{display:flex;flex-direction:column;gap:2px;font-size:12px;color:#344252}select,input,textarea{font:inherit;font-size:13px;border:1px solid #b7c1cc;border-radius:4px;padding:5px;background:#fff;color:#17212c}textarea{min-height:43px;resize:vertical}
.footer{font-size:13px;color:#4b5664;margin:14px 0 30px}.warn{color:#7a3d00;font-weight:650}.complete{color:#166534}.partial{color:#8a4b08}
@media(max-width:600px){header{position:static;padding:12px}main{padding:0 8px}.frame-grid{grid-template-columns:1fr}.audio-box{grid-template-columns:1fr}.audio-box strong,.audio-box .metrics{grid-column:1}.toolbar button{flex:1}}
</style>
</head>
<body>
<header>
<h1>RFC-006 自然素材逐帧／声音窗口人工复核</h1>
<p class="notice">素材：Tears of Steel Rec.709 审阅副本 · 17,620 帧 · 12 个分布窗口共 576 帧（3.269%）。本工具仅帮助审阅；机器提示不是真值，也不代表产品通过。审阅素材依 CC BY 3.0 标示，但演员肖像与隐私权不随素材许可授予。请勿发布审阅包。</p>
<p class="notice">来源视频 SHA-256：<code>__VIDEO_HASH__</code>。配套 PCM SHA-256：<code>__AUDIO_HASH__</code>。声音窗口按 24 fps 时间线坐标截取；容器时间戳和静帧对齐不能证明口型或声学同步。最后一个音频窗口短 3,533 个采样（约 73.6 ms）。</p>
<div class="toolbar"><label>审阅人<input id="reviewer" type="text" autocomplete="name" placeholder="填写审核人姓名"></label><button id="export-video">导出画面 CSV</button><button id="export-audio">导出声音 CSV</button><button id="progress-json">下载进度备份</button><span id="progress">加载中…</span></div>
<p id="storage-notice" class="notice" role="status"></p>
</header>
<main id="samples"></main>
<p class="footer">操作：对每个画面样本逐帧查看原始解码缩略图，分别给六项现象填 1（存在）或 0（不存在）；留空表示未检查，unclear 仅用于不能判定。再判断剪辑意图与是否需修改。声音按每段约 2 秒试听并独立填写。点击图片可原尺寸查看（仍为 640 像素宽审阅缩略图）。建议完成一个样本后导出 CSV 备份。被下载的 CSV 请由项目负责人保存到审阅记录中；不能将未检查或没提示的帧算成阴性。</p>
<script id="data" type="application/json">__DATA__</script>
<script>
(function(){
const source=JSON.parse(document.getElementById('data').textContent), rows=source.rows, excerpts=source.excerpts;
const videoSha256='__VIDEO_HASH__', audioSha256='__AUDIO_HASH__';
const videoTruths=[['truthNearBlack','近黑画面'],['truthRepeatedFrame','完全重复画面'],['truthCameraJitter','相机抖动'],['truthMotionBlur','运动模糊'],['truthSubtitleOcclusion','字幕遮挡'],['truthAspectMismatch','画幅不匹配']];
const audioTruths=[['truthAudibleDistortion','可听失真／削波'],['truthDialogueMasking','对白被掩蔽'],['truthUnintendedSilence','非预期静音'],['truthAudibleNoise','可听底噪／噪声']];
const videoExtras=[['editorialIntent','剪辑意图',[['','未填写'],['intended','有意'],['unintended','无意'],['unclear','不确定']]],['requiresCorrection','是否需要修改',[['','未填写'],['yes','是'],['no','否'],['unclear','不确定']]]];
const audioExtras=[['audioVideoSyncAssessment','音画听感',[['','未检查'],['synchronized','听感同步'],['audio_leads','声音早于画面'],['audio_lags','声音晚于画面'],['unclear','不确定']]],['audioEditorialIntent','声音意图',[['','未填写'],['intended','有意'],['unintended','无意'],['unclear','不确定']]],['audioRequiresCorrection','是否需要修改',[['','未填写'],['yes','是'],['no','否'],['unclear','不确定']]]];
 const legacyKey='rfc006-natural-review-__VIDEO_HASH__',key=legacyKey+'-layout2';
 let saved={},legacySaved=false;try{const current=localStorage.getItem(key),previous=current===null?localStorage.getItem(legacyKey):null;legacySaved=previous!==null;saved=JSON.parse(current??previous??'{}')}catch(_){saved={}}
 if(!saved||typeof saved!=='object'||Array.isArray(saved))saved={};
 const validSaved=(saved.videoSha256===undefined||saved.videoSha256===videoSha256)&&(saved.audioSha256===undefined||saved.audioSha256===audioSha256);
 function restoreHumanFields(current,previous,coordinate,fields){
  if(!validSaved||!Array.isArray(previous))return;
  const byCoordinate=new Map(),duplicates=new Set();
  previous.forEach(function(item){if(!item||item.reviewVideoSha256!==videoSha256||item.reviewAudioSha256!==audioSha256)return;const id=String(item[coordinate]);if(byCoordinate.has(id))duplicates.add(id);byCoordinate.set(id,item)});
  current.forEach(function(item){const id=String(item[coordinate]),prior=byCoordinate.get(id);if(!prior||duplicates.has(id))return;fields.forEach(function(field){if(typeof prior[field]==='string')item[field]=prior[field]})});
 }
 restoreHumanFields(rows,saved.rows,'sourceFrame',[...videoTruths.map(function(x){return x[0]}),'editorialIntent','requiresCorrection','reviewedBy','notes']);
 if(!legacySaved)restoreHumanFields(excerpts,saved.excerpts,'firstFrame',[...audioTruths.map(function(x){return x[0]}),'audioVideoSyncAssessment','audioEditorialIntent','audioRequiresCorrection','reviewedBy','audioNotes']);
 if(legacySaved)document.getElementById('storage-notice').textContent='已恢复旧版画面进度；声音记录请重新试听填写，旧记录仍保留在本机。';
rows.forEach(function(row){row.reviewVideoSha256=videoSha256;row.reviewAudioSha256=audioSha256});
excerpts.forEach(function(item){item.reviewVideoSha256=videoSha256;item.reviewAudioSha256=audioSha256});
 const reviewer=document.getElementById('reviewer'); reviewer.value=validSaved&&typeof saved.reviewer==='string'?saved.reviewer:'';
let saveTimer=null;
 function save(){if(saveTimer){clearTimeout(saveTimer);saveTimer=null}try{localStorage.setItem(key,JSON.stringify({videoSha256:videoSha256,audioSha256:audioSha256,rows:rows,excerpts:excerpts,reviewer:reviewer.value}));updateProgress()}catch(error){document.getElementById('progress').textContent='浏览器无法保存进度，请立即导出 CSV 或下载进度备份。'}}
function scheduleSave(){if(saveTimer)clearTimeout(saveTimer);saveTimer=setTimeout(save,350)}
window.addEventListener('beforeunload',function(){if(saveTimer)save()});
function escapeHtml(value){return String(value==null?'':value).replace(/[&<>"']/g,function(ch){return {'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]})}
function options(items,value){return items.map(function(item){return '<option value="'+item[0]+'" '+(String(value||'')===item[0]?'selected':'')+'>'+item[1]+'</option>'}).join('')}
function selectControl(row,field,label){return '<label>'+label+'<select data-row="'+row.sourceFrame+'" data-field="'+field+'">'+options([['','未检查'],['1','存在 (1)'],['0','不存在 (0)'],['unclear','无法判定']],row[field])+'</select></label>'}
function extraControl(row,field,label,choices){return '<label>'+label+'<select data-row="'+row.sourceFrame+'" data-field="'+field+'">'+options(choices,row[field])+'</select></label>'}
function audioSelect(excerpt,field,label){return '<label>'+label+'<select data-audio="'+excerpt.firstFrame+'" data-field="'+field+'">'+options([['','未检查'],['1','存在 (1)'],['0','不存在 (0)'],['unclear','无法判定']],excerpt[field])+'</select></label>'}
function audioExtraControl(excerpt,field,label,choices){return '<label>'+label+'<select data-audio="'+excerpt.firstFrame+'" data-field="'+field+'">'+options(choices,excerpt[field])+'</select></label>'}
function groupRows(){const result={}; rows.forEach(function(row,index){(result[row.sampleId]||(result[row.sampleId]=[])).push({row:row,index:index})});return result}
function progressForSample(sampleId){const list=groupRows()[sampleId]||[];const first=list[0]&&list[0].row.sourceFrame;return first}
const bySample=groupRows(), host=document.getElementById('samples');
 Object.keys(bySample).sort(function(a,b){return Number(bySample[a][0].row.sourceFrame)-Number(bySample[b][0].row.sourceFrame)}).forEach(function(sampleId,sampleIndex){
  const list=bySample[sampleId], first=Number(list[0].row.sourceFrame), audio=excerpts.find(function(item){return Number(item.firstFrame)===first}), details=document.createElement('details');details.className='sample';details.open=sampleIndex===0;
 const summary=document.createElement('summary');summary.textContent='窗口 '+sampleId+' · 帧 '+first+'–'+(first+47)+' · '+list.length+' 帧';details.appendChild(summary);
 const body=document.createElement('div');body.className='sample-body';
 const note=document.createElement('div');note.className='sample-note';note.textContent='机器提示用于定位。空白或未提示不代表问题不存在；raw frame repeat 列来自逐帧哈希，仅确认帧字节相同，不判断是否有意。';body.appendChild(note);
 const audioBox=document.createElement('section');audioBox.className='audio-box';
 const audioPath='audio/window_'+String(sampleIndex+1).padStart(2,'0')+'.wav';
 const avPath='av/window_'+String(sampleIndex+1).padStart(2,'0')+'.mp4';
 const posterPath='frames/frame_'+String(list[0].index+1).padStart(6,'0')+'.jpg';
 const cueRules=Object.keys(audio.findingsByRule||{}).filter(function(rule){return audio.findingsByRule[rule]>0}).join(', ')||'本窗口无产品声音线索';
 const metrics=audio.channels.map(function(ch){return ch.label+': peak '+Number(ch.peak).toFixed(6)+' ('+Number(ch.peakDbfs).toFixed(2)+' dBFS), RMS '+Number(ch.rms).toFixed(6)+' ('+Number(ch.rmsDbfs).toFixed(2)+' dBFS), true peak '+Number(ch.truePeakDbtp).toFixed(2)+' dBTP'}).join(' · ');
 audioBox.innerHTML='<strong>同步画面与声音 '+first+'–'+(first+48)+' 帧</strong><video class="av-preview" controls playsinline preload="metadata" poster="'+posterPath+'" src="'+avPath+'"></video><audio controls preload="metadata" src="'+audioPath+'"></audio><span class="metrics">画面播放器含对应窗口 AAC 声音；独立 WAV 为 48 kHz／16-bit PCM。'+escapeHtml(metrics)+'<br>产品声音线索：'+escapeHtml(cueRules)+' · 采样 '+audio.firstSample+'–'+audio.endSample+'</span>';
 const audioNote=document.createElement('p');audioNote.className='sample-note';audioNote.textContent='用左侧单一画面播放器判断音画关系，浏览器硬件播放同一 MP4 中的音画流；右侧独立 PCM 可单独试听声音。稀疏样本不能代表全片。最后窗口产品来源音频缺少 73.6 ms，联合试听画面保留该尾部缺口，不补造源声音。';audioBox.appendChild(audioNote);
 const audioLabels=document.createElement('div');audioLabels.className='audio-labels';
 audioTruths.forEach(function(item){audioLabels.insertAdjacentHTML('beforeend',audioSelect(audio,item[0],item[1]))});
 audioExtras.forEach(function(item){audioLabels.insertAdjacentHTML('beforeend',audioExtraControl(audio,item[0],item[1],item[2]))});
 audioLabels.insertAdjacentHTML('beforeend','<label>声音备注<textarea data-audio="'+audio.firstFrame+'" data-field="audioNotes">'+escapeHtml(audio.audioNotes||'')+'</textarea></label>');audioBox.appendChild(audioLabels);body.appendChild(audioBox);
 const grid=document.createElement('div');grid.className='frame-grid';
 list.forEach(function(entry){const row=entry.row, card=document.createElement('article');card.className='frame';
  const cues=(row.detectedRules||'').split(',').filter(Boolean).join(', ')||'无产品画面提示';
  card.innerHTML='<img loading="lazy" src="frames/frame_'+String(entry.index+1).padStart(6,'0')+'.jpg" alt="源帧 '+escapeHtml(row.sourceFrame)+'，时间码 '+escapeHtml(row.timecode24)+'"><h3>源帧 '+escapeHtml(row.sourceFrame)+' · '+escapeHtml(row.timecode24)+' · '+Number(row.timeSeconds).toFixed(3)+' s</h3><div class="cue">产品画面线索：'+escapeHtml(cues)+'</div><div class="machine">原始帧完全重复（独立哈希）：'+(row.machineRawFrameRepeat==='1'?'是':'否')+' · 产品声音区间：'+escapeHtml(row.productAudioCueRules||'无映射线索')+'</div>';
  const labels=document.createElement('div');labels.className='labels';videoTruths.forEach(function(item){labels.insertAdjacentHTML('beforeend',selectControl(row,item[0],item[1]))});
  videoExtras.forEach(function(item){labels.insertAdjacentHTML('beforeend',extraControl(row,item[0],item[1],item[2]))});
  labels.insertAdjacentHTML('beforeend','<label>画面备注<textarea data-row="'+row.sourceFrame+'" data-field="notes">'+escapeHtml(row.notes||'')+'</textarea></label>');card.appendChild(labels);grid.appendChild(card);
 });
 body.appendChild(grid);details.appendChild(body);host.appendChild(details);
});
document.addEventListener('change',function(event){const el=event.target;if(el.dataset.row!==undefined){const row=rows.find(function(x){return String(x.sourceFrame)===el.dataset.row});if(row)row[el.dataset.field]=el.value;save()}else if(el.dataset.audio!==undefined){const item=excerpts.find(function(x){return String(x.firstFrame)===el.dataset.audio});if(item)item[el.dataset.field]=el.value;save()}else if(el===reviewer)save()});
document.addEventListener('input',function(event){const el=event.target;if(el.dataset.row!==undefined||el.dataset.audio!==undefined){const list=el.dataset.row!==undefined?rows:excerpts;const keyField=el.dataset.row!==undefined?'sourceFrame':'firstFrame';const wanted=el.dataset.row!==undefined?el.dataset.row:el.dataset.audio;const item=list.find(function(x){return String(x[keyField])===wanted});if(item)item[el.dataset.field]=el.value;scheduleSave()}else if(el===reviewer)scheduleSave()});
function download(name,text,mime){const link=document.createElement('a');link.href=URL.createObjectURL(new Blob([text],{type:mime}));link.download=name;link.click();setTimeout(function(){URL.revokeObjectURL(link.href)},30000)}
async function saveReview(kind,text,filename){save();try{const response=await fetch('api/reviews/'+kind,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({content:text})});if(!response.ok)throw Error('local review server returned '+response.status);const result=await response.json();document.getElementById('progress').textContent='已保存 '+result.path+' · 可继续复核';}catch(error){download(filename,text,filename.endsWith('.json')?'application/json;charset=utf-8':'text/csv;charset=utf-8');document.getElementById('progress').textContent='浏览器下载已启动；建议使用本地复核服务器直接保存。';}}
function csvEscape(value){const s=String(value==null?'':value);return '"'+s.replace(/"/g,'""')+'"'}
function csvFor(items,fields){return fields.map(csvEscape).join(',')+'\r\n'+items.map(function(item){return fields.map(function(field){return csvEscape(item[field])}).join(',')}).join('\r\n')+'\r\n'}
const videoFields=Object.keys(rows[0]||{});const audioFields=['sampleId','firstFrame','endFrame','firstSample','endSample','reviewVideoSha256','reviewAudioSha256','productCueRules','leftPeak','leftRms','leftTruePeakDbtp','rightPeak','rightRms','rightTruePeakDbtp',...audioTruths.map(function(x){return x[0]}),'audioVideoSyncAssessment','audioEditorialIntent','audioRequiresCorrection','reviewedBy','audioNotes'];
excerpts.forEach(function(item,index){const sourceAudio=item.channels||[];item.sampleId=String(index+1).padStart(2,'0');item.productCueRules=Object.keys(item.findingsByRule||{}).filter(function(rule){return item.findingsByRule[rule]>0}).join(';');item.leftPeak=sourceAudio[0]?sourceAudio[0].peak:'';item.leftRms=sourceAudio[0]?sourceAudio[0].rms:'';item.leftTruePeakDbtp=sourceAudio[0]?sourceAudio[0].truePeakDbtp:'';item.rightPeak=sourceAudio[1]?sourceAudio[1].peak:'';item.rightRms=sourceAudio[1]?sourceAudio[1].rms:'';item.rightTruePeakDbtp=sourceAudio[1]?sourceAudio[1].truePeakDbtp:'';item.audioNotes=item.audioNotes||'';});
document.getElementById('export-video').addEventListener('click',function(){if(!reviewer.value.trim()&&!confirm('审阅人姓名为空。仍要导出吗？'))return;rows.forEach(function(row){if(reviewer.value.trim()&&(videoTruths.some(function(x){return row[x[0]]!==''&&row[x[0]]!=null})||row.editorialIntent||row.requiresCorrection))row.reviewedBy=reviewer.value.trim()});saveReview('visual','\ufeff'+csvFor(rows,videoFields),'natural-finding-labels-reviewed.csv')});
document.getElementById('export-audio').addEventListener('click',function(){if(!reviewer.value.trim()&&!confirm('审阅人姓名为空。仍要导出吗？'))return;excerpts.forEach(function(item){if(reviewer.value.trim()&&(audioTruths.some(function(x){return item[x[0]]!==''&&item[x[0]]!=null})||item.audioVideoSyncAssessment||item.audioEditorialIntent||item.audioRequiresCorrection))item.reviewedBy=reviewer.value.trim()});saveReview('audio','\ufeff'+csvFor(excerpts,audioFields),'natural-audio-window-labels-reviewed.csv')});
document.getElementById('progress-json').addEventListener('click',function(){saveReview('progress',JSON.stringify({videoSha256:videoSha256,audioSha256:audioSha256,reviewer:reviewer.value,rows:rows,excerpts:excerpts},null,2),'natural-review-progress.json')});
function updateProgress(){let doneFrames=0,filled=Object.fromEntries(videoTruths.map(function(x){return [x[0],0]}));rows.forEach(function(row){videoTruths.forEach(function(x){if(['0','1','unclear'].includes(String(row[x[0]])))filled[x[0]]++});if(videoTruths.every(function(x){return ['0','1','unclear'].includes(String(row[x[0]]))})&&row.editorialIntent&&row.requiresCorrection&&reviewer.value.trim())doneFrames++});let doneAudio=0;excerpts.forEach(function(item){if(audioTruths.every(function(x){return ['0','1','unclear'].includes(String(item[x[0]]))})&&item.audioVideoSyncAssessment&&item.audioEditorialIntent&&item.audioRequiresCorrection&&reviewer.value.trim())doneAudio++});document.getElementById('progress').textContent='画面完整记录 '+doneFrames+'/576 · 声音完整窗口 '+doneAudio+'/12 · 已填写真值 '+videoTruths.map(function(x){return x[1]+' '+filled[x[0]]+'/576'}).join('；');}
updateProgress();
})();
</script>
</body>
</html>'''
    return template.replace("__VIDEO_HASH__", escaped_hash).replace("__AUDIO_HASH__", html.escape(audio_hash)).replace("__DATA__", data)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--video", default=str(DEFAULT_VIDEO))
    parser.add_argument("--audio", default=str(DEFAULT_AUDIO))
    parser.add_argument("--labels", default=str(DEFAULT_LABELS))
    parser.add_argument("--product-report", default=str(DEFAULT_PRODUCT))
    parser.add_argument("--frame-audit", default=str(DEFAULT_FRAME_AUDIT))
    parser.add_argument("--ffmpeg")
    parser.add_argument("--output", default=str(DEFAULT_OUTPUT))
    args = parser.parse_args()

    video, audio = Path(args.video).resolve(), Path(args.audio).resolve()
    labels, product_path = Path(args.labels).resolve(), Path(args.product_report).resolve()
    frame_audit_path, output = Path(args.frame_audit).resolve(), Path(args.output).resolve()
    for required in (video, audio, labels, product_path, frame_audit_path):
        if not required.is_file():
            raise RuntimeError(f"Required review input is missing: {required}")
    if output.exists():
        raise RuntimeError(f"Output already exists; choose a new directory so review data is not overwritten: {output}")

    actual_video_hash, actual_audio_hash = sha256(video), sha256(audio)
    if actual_video_hash != EXPECTED_VIDEO_SHA256:
        raise RuntimeError(f"Review-video SHA-256 mismatch: {actual_video_hash}")
    if actual_audio_hash != EXPECTED_AUDIO_SHA256:
        raise RuntimeError(f"Review-audio SHA-256 mismatch: {actual_audio_hash}")
    frame_audit = json.loads(frame_audit_path.read_text(encoding="utf-8"))
    if frame_audit.get("sourceSha256", "").lower() != actual_video_hash:
        raise RuntimeError("Full-frame hash audit does not refer to this review video.")
    if int(frame_audit.get("decodedFrameCount", -1)) != EXPECTED_FRAMES:
        raise RuntimeError("Full-frame hash audit does not cover the expected complete video.")

    fields, rows = load_rows(labels)
    report, excerpts = load_audio_excerpts(product_path)
    if int(report.get("audioSourceSamples", -1)) != 35236467:
        raise RuntimeError("Product audio report does not refer to the expected extracted PCM sample count.")
    ffmpeg = find_ffmpeg(args.ffmpeg)
    output.mkdir(parents=True)
    (output / "frames").mkdir()
    (output / "audio").mkdir()
    (output / "av").mkdir()

    select_ranges = "+".join(f"between(n\\,{start}\\,{start + 47})" for start in EXPECTED_STARTS)
    frame_pattern = output / "frames/frame_%06d.jpg"
    run([
        str(ffmpeg), "-hide_banner", "-v", "error", "-i", str(video),
        "-vf", f"select={select_ranges},scale=640:-2",
        "-fps_mode", "passthrough", "-q:v", "5", "-start_number", "1", "-y", str(frame_pattern),
    ])
    generated = sorted((output / "frames").glob("frame_*.jpg"))
    if len(generated) != len(rows):
        raise RuntimeError(f"Expected {len(rows)} exact sample-frame thumbnails; generated {len(generated)}")

    ffprobe = ffmpeg.with_name("ffprobe.exe")
    if not ffprobe.is_file():
        raise RuntimeError(f"Fixed FFprobe executable not found beside FFmpeg: {ffprobe}")
    audio_windows = []
    video_windows = []
    for index, excerpt in enumerate(excerpts, start=1):
        first_sample, end_sample = int(excerpt["firstSample"]), int(excerpt["endSample"])
        target = output / f"audio/window_{index:02d}.wav"
        run([
            str(ffmpeg), "-hide_banner", "-v", "error", "-i", str(audio),
            "-af", f"atrim=start_sample={first_sample}:end_sample={end_sample},asetpts=PTS-STARTPTS",
            "-c:a", "pcm_s16le", "-y", str(target),
        ])
        audio_windows.append({
            "sampleId": f"{index:02d}",
            "path": target.relative_to(output).as_posix(),
            "firstFrame": int(excerpt["firstFrame"]),
            "endFrame": int(excerpt["endFrame"]),
            "firstSample": first_sample,
            "endSample": end_sample,
            "fileBytes": target.stat().st_size,
            "sha256": sha256(target),
        })
        with wave.open(str(target), "rb") as wav:
            expected_samples = min(end_sample, 35236467) - first_sample
            if (wav.getframerate() != 48000 or wav.getnchannels() != 2 or wav.getsampwidth() != 2
                    or wav.getnframes() != expected_samples):
                raise RuntimeError(f"PCM review window format or sample coverage mismatch: {target}")
        audio_windows[-1]["sampleCount"] = expected_samples
        first_frame, end_frame = int(excerpt["firstFrame"]), int(excerpt["endFrame"])
        av_target = output / f"av/window_{index:02d}.mp4"
        expected_samples = min(end_sample, 35236467) - first_sample
        run([
            str(ffmpeg), "-hide_banner", "-v", "error",
            "-ss", f"{first_frame / 24:.9f}", "-i", str(video),
            "-ss", f"{first_sample / 48000:.9f}", "-i", str(audio),
            "-map", "0:v:0", "-map", "1:a:0", "-frames:v", str(end_frame - first_frame),
            "-vf", "scale=640:267:flags=lanczos,setsar=1,format=yuv444p,pad=640:268:0:0:black,format=yuv420p",
            "-af", f"atrim=end_sample={expected_samples},asetpts=PTS-STARTPTS",
            "-c:v", "libopenh264", "-b:v", "900k", "-r", "24",
            "-c:a", "aac", "-b:a", "192k", "-ar", "48000", "-ac", "2",
            "-video_track_timescale", "24000", "-movflags", "+faststart", "-y", str(av_target),
        ])
        probe_result = json.loads(run([
            str(ffprobe), "-v", "error", "-count_frames",
            "-show_entries", "stream=index,codec_type,codec_name,width,height,sample_aspect_ratio,avg_frame_rate,time_base,start_pts,start_time,duration,nb_read_frames,sample_rate,channels",
            "-of", "json", str(av_target),
        ]))
        streams = probe_result.get("streams", [])
        video_streams = [stream for stream in streams if stream.get("codec_type") == "video"]
        audio_streams = [stream for stream in streams if stream.get("codec_type") == "audio"]
        if len(streams) != 2 or len(video_streams) != 1 or len(audio_streams) != 1:
            raise RuntimeError(f"Combined review window must have exactly one video and one audio stream: {av_target}")
        video_stream, audio_stream = video_streams[0], audio_streams[0]
        if (video_stream.get("codec_name") != "h264" or video_stream.get("avg_frame_rate") != "24/1"
                or video_stream.get("width") != 640 or video_stream.get("height") != 268
                or video_stream.get("sample_aspect_ratio") != "1:1"
                or video_stream.get("time_base") != "1/24000" or int(video_stream.get("start_pts", -1)) != 0
                or int(video_stream.get("nb_read_frames", -1)) != end_frame - first_frame
                or audio_stream.get("codec_name") != "aac" or audio_stream.get("sample_rate") != "48000"
                or audio_stream.get("channels") != 2 or audio_stream.get("time_base") != "1/48000"
                or int(audio_stream.get("start_pts", -1)) != 0 or abs(float(audio_stream.get("duration", 0)) - expected_samples / 48000) > 0.025):
            raise RuntimeError(f"Synchronized audio/video inventory does not match [{first_frame},{end_frame}): {streams}")
        video_windows.append({
            "sampleId": f"{index:02d}",
            "path": av_target.relative_to(output).as_posix(),
            "firstFrame": first_frame,
            "endFrame": end_frame,
            "firstSample": first_sample,
            "endSample": end_sample,
            "sourceAvailableSamples": expected_samples,
            "video": video_stream,
            "audio": audio_stream,
            "fileBytes": av_target.stat().st_size,
            "sha256": sha256(av_target),
        })

    html_path = output / "index.html"
    html_path.write_text(build_html(rows, excerpts, actual_video_hash, actual_audio_hash), encoding="utf-8", newline="\n")
    manifest = {
        "createdUtc": datetime.now(timezone.utc).isoformat(),
        "tool": "build-natural-review-pack.py",
        "inputs": {
            "reviewVideo": {"path": str(video), "sha256": actual_video_hash, "decodedFrameCount": EXPECTED_FRAMES, "sampleWidth": 640},
            "audioPcm": {"path": str(audio), "sha256": actual_audio_hash, "sampleRate": 48000, "channels": 2, "bitsPerSample": 24, "sampleCount": 35236467},
            "labelTemplate": {"path": str(labels), "rowCount": len(rows), "columns": fields},
            "productReport": str(product_path),
            "frameAudit": str(frame_audit_path),
            "ffmpeg": str(ffmpeg),
        },
        "sampleWindows": [{"sampleId": f"{i + 1:02d}", "firstFrame": start, "endFrame": start + 48} for i, start in enumerate(EXPECTED_STARTS)],
        "thumbnails": {"count": len(generated), "directory": "frames/", "sequence": "source frame order, frame_000001.jpg through frame_000576.jpg"},
        "audioPlaybackFormat": "standalone 48 kHz stereo 16-bit PCM WAV; combined A/V preview uses AAC in the same MP4 to retain browser-managed stream synchronization",
        "audioWindows": audio_windows,
        "synchronizedAvPreviews": video_windows,
        "limitations": [
            "Only 576 of 17,620 source frames (3.269%) are visually sampled; this pack is not a full-film false-positive or false-negative study.",
            "Audio excerpts follow timeline sample coordinates. They are sparse listening prompts and do not prove acoustic or lip synchronization.",
            "The final audio excerpt is short by 3,533 samples (about 73.6 ms) because the source PCM ends before the video.",
            "All human truth, editorial intent, correction, reviewer and note fields start blank. Machine cues and exact frame hashes are not human judgments.",
            "Keep this locally for authorized review. CC BY 3.0 movie licensing does not grant actor image or privacy rights for publication.",
        ],
    }
    (output / "manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"Created local review pack: {output}")
    print(f"Exact sample thumbnails: {len(generated)}; synchronized A/V windows: {len(audio_windows)}")
    print(f"Source SHA-256 verified: video={actual_video_hash}; audio={actual_audio_hash}")
    print(f"Open: {html_path}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as error:
        print(f"ERROR: {error}", file=sys.stderr)
        raise SystemExit(1)
