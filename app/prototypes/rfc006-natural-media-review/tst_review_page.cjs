// Run against a generated pack in a fresh browser context. Never saves reviewer labels to the server.
const assert = require('node:assert/strict');
const { chromium } = require('playwright');

(async () => {
  const url = process.argv[2];
  if (!url || !/^http:\/\/127\.0\.0\.1:\d+\/$/.test(url)) throw Error('Pass a loopback review URL.');
  const browser = await chromium.launch({ channel: 'msedge', headless: true });
  try {
    const context = await browser.newContext();
    const page = await context.newPage();
    // Recovery checks do not exercise media decode; avoid loading 600 resources in every case.
    await page.route('**/{frames,audio,av}/**', route => route.fulfill({ status: 204, body: '' }));
    await page.route('**/api/reviews/**', route => route.fulfill({
      status: 201, contentType: 'application/json', body: JSON.stringify({ path: 'TEST-ONLY-NO-FILE-WRITTEN' }),
    }));
    await page.goto(url, { waitUntil: 'domcontentloaded' });
    await page.locator('#reviewer').waitFor();
    const original = await page.locator('#data').evaluate(el => JSON.parse(el.textContent));
    const windows = await page.locator('details.sample').evaluateAll(items => items.map(item => ({
      summary: item.querySelector('summary').textContent,
      firstPicture: Number(item.querySelector('select[data-row]').dataset.row),
      firstAudio: Number(item.querySelector('select[data-audio]').dataset.audio),
      videoUrl: item.querySelector('video').getAttribute('src'),
    })));
    const starts = [0,1600,3200,4800,6400,8000,9600,11200,12800,14400,16000,17572];
    assert.deepEqual(windows.map(item => item.firstPicture), starts);
    assert.deepEqual(windows.map(item => item.firstAudio), starts);
    windows.forEach((item, index) => assert.equal(item.videoUrl, `av/window_${String(index + 1).padStart(2, '0')}.mp4`));
    console.log('PASS: all 12 windows retain picture/audio source order, including 10, 11 and 12.');
    const videoHash = original.rows[0].reviewVideoSha256 || 'f6cc309d0b14e3687d98c787abc111d814889b3920ea734e07cae376bb30866b';
    const audioHash = '8b8482ed217f251da8e6b03e9888e2fb8422a27f098f1ab8d324905626ecfc45';
    const legacyKey = 'rfc006-natural-review-' + videoHash;
    const key = legacyKey + '-layout2';
    const seed = async value => {
      await page.evaluate(({ key, value }) => localStorage.setItem(key, JSON.stringify(value)), { key, value });
      await page.reload({ waitUntil: 'domcontentloaded' });
      await page.locator('select[data-row="0"][data-field="truthNearBlack"]').waitFor();
    };
    const pinned = row => ({ ...row, reviewVideoSha256: videoHash, reviewAudioSha256: audioHash });
    await seed({ reviewer: 'AUTOMATION SENTINEL', rows: [
      { ...pinned(original.rows[1]), truthNearBlack: '1', detectedRules: 'TAMPERED', timecode24: 'TAMPERED' },
      { ...pinned(original.rows[0]), truthNearBlack: '0', detectedRules: 'TAMPERED', timecode24: 'TAMPERED' },
    ], excerpts: [{ ...pinned(original.excerpts[0]), firstSample: 99, channels: [], truthAudibleNoise: '1' }] });
    assert.equal(await page.locator('select[data-row="0"][data-field="truthNearBlack"]').inputValue(), '0');
    assert.equal(await page.locator('select[data-row="1"][data-field="truthNearBlack"]').inputValue(), '1');
    assert.equal(await page.locator('select[data-audio="0"][data-field="truthAudibleNoise"]').inputValue(), '1');
    assert.equal((await page.locator('#samples').textContent()).includes('TAMPERED'), false);
    await page.locator('#reviewer').fill('AUTOMATION SENTINEL UPDATED');
    await page.locator('#reviewer').dispatchEvent('change');
    const cached = await page.evaluate(key => JSON.parse(localStorage.getItem(key)), key);
    assert.equal(cached.rows[0].detectedRules, original.rows[0].detectedRules);
    assert.equal(cached.excerpts[0].firstSample, original.excerpts[0].firstSample);
    assert.deepEqual(cached.excerpts[0].channels, original.excerpts[0].channels);
    assert.equal(cached.audioSha256, audioHash);
    console.log('PASS: shuffled annotations restore by coordinate; machine metadata stays current.');

    await seed({ rows: [{ ...pinned(original.rows[0]), reviewAudioSha256: 'wrong', truthNearBlack: '1' }] });
    assert.equal(await page.locator('select[data-row="0"][data-field="truthNearBlack"]').inputValue(), '');
    await seed({ audioSha256: 'wrong', reviewer: 'WRONG SOURCE', rows: [{ ...pinned(original.rows[0]), truthNearBlack: '1' }] });
    assert.equal(await page.locator('#reviewer').inputValue(), '');
    assert.equal(await page.locator('select[data-row="0"][data-field="truthNearBlack"]').inputValue(), '');
    await seed({ rows: [0, 1].map(() => ({ ...pinned(original.rows[0]), truthNearBlack: '1' })) });
    assert.equal(await page.locator('select[data-row="0"][data-field="truthNearBlack"]').inputValue(), '');
    await seed(null);
    assert.equal(await page.locator('select[data-row="0"][data-field="truthNearBlack"]').inputValue(), '');
    console.log('PASS: mismatched sources and duplicate saved coordinates are not restored.');

    await page.evaluate(({ key, legacyKey, videoHash, audioHash }) => {
      localStorage.removeItem(key);
      localStorage.setItem(legacyKey, JSON.stringify({
        rows: [{ sourceFrame: 0, reviewVideoSha256: videoHash, reviewAudioSha256: audioHash, truthNearBlack: '1' }],
        excerpts: [{ firstFrame: 0, reviewVideoSha256: videoHash, reviewAudioSha256: audioHash, truthAudibleNoise: '1' }],
      }));
    }, { key, legacyKey, videoHash, audioHash });
    const legacyBytes = await page.evaluate(key => localStorage.getItem(key), legacyKey);
    await page.reload({ waitUntil: 'domcontentloaded' });
    assert.equal(await page.locator('select[data-row="0"][data-field="truthNearBlack"]').inputValue(), '1');
    assert.equal(await page.locator('select[data-audio="0"][data-field="truthAudibleNoise"]').inputValue(), '');
    assert.match(await page.locator('#storage-notice').textContent(), /声音记录请重新试听/);
    await page.locator('#reviewer').dispatchEvent('change');
    assert.equal(await page.evaluate(key => localStorage.getItem(key), legacyKey), legacyBytes);
    console.log('PASS: legacy audio needs review again; original local backup is preserved.');

    await page.evaluate(() => {
      Storage.prototype.setItem = function () { throw new DOMException('test quota exhausted', 'QuotaExceededError'); };
    });
    await page.locator('select[data-row="0"][data-field="truthNearBlack"]').selectOption('1');
    assert.match(await page.locator('#progress').textContent(), /浏览器无法保存进度/);
    await page.locator('#progress-json').click();
    await page.getByText('已保存 TEST-ONLY-NO-FILE-WRITTEN · 可继续复核', { exact: true }).waitFor();
    console.log('PASS: storage failure is visible and explicit export still works.');
    await context.close();
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
