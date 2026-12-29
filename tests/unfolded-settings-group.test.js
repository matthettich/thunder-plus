// (owner, 28 Dec: "move that right and make them side by side so that they're easy to tap. Like they were", and ROWS and REC with them) the unfolded Fold with Passport on, in Flat grip (one top line):
// BPM, LPB, ROWS, REC stand on one row at the right, against the folder button, a button's width or more clear of the tabs. Build 922 had stacked BPM over LPB and left the group beside the tabs.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const PW = process.env.PLAYWRIGHT || [path.join(__dirname, '..', 'node_modules/playwright/index.mjs'), '/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
for (const [w, h, wav] of [[800, 700], [843, 543], [843, 543, true], [880, 700, true], [960, 690], [960, 690, true], [1010, 870], [1100, 900]]) {
  test(`in a real page (${w}x${h}, the unfolded Fold, touch, Passport on, Flat grip${wav ? ', WAV on' : ''}): BPM and LPB side by side, the settings group at the right`, { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 120000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot } = await import('./sweep/ui-lib.mjs');
    const B = await boot({ width: w, height: h, mobile: true, dpr: 2.625, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-passport-v1': '1', 'thunderplus-unfold-v1': '1', 'thunderplus-cmd-v1': '1', ...(wav ? { 'thunderplus-mobile-waves-v1': '1', 'thunderplus-mobile-chains-v1': '1' } : {}) } });
    try {
      for (const screen of ['song', 'phrase']) {
        await B.page.evaluate(s => { document.querySelector('#segView button[data-sv=tracker]').click(); const t = document.querySelector(`#tTabs button[data-v=${s}]`); if (t) t.click(); }, screen);
        await B.page.waitForTimeout(400);
        const m = await B.page.evaluate(() => {
          const box = e => { const r = e.getBoundingClientRect(); return { id: e.id || e.dataset.sv || e.textContent.trim(), l: r.left, r: r.right, t: r.top, b: r.bottom, w: r.width, h: r.height }; };
          const all = s => [...document.querySelectorAll(s)].filter(e => e.getBoundingClientRect().width > 0).map(box);
          return { bpm: all('#tClkB')[0], lpb: all('#tClkT')[0], group: all('#tClk, #tRowsBar button, #tRecBar button:not([hidden])'), nav: all('#segView button, #tTabs button'), right: all('.top #bFile, .top #bSet, .top #tSong, .top .tcpu'), width: document.documentElement.clientWidth };
        });
        const why = screen + ' ' + JSON.stringify(m), { bpm, lpb, group, nav, right } = m, mid = x => (x.t + x.b) / 2;
        assert.ok(bpm && lpb, why);
        assert.ok(Math.abs(mid(bpm) - mid(lpb)) <= 1 && lpb.l >= bpm.r, 'side by side, LPB right of BPM: ' + why);
        assert.equal(nav.some(x => x.id === 'WAV' || /waves/i.test(x.id)), !!wav, why);
        assert.ok(bpm.w >= 25 && bpm.h >= 39.5 && lpb.w >= 18 && lpb.h >= 39.5, 'tap targets (build 921 had 25x32 and 11x32): ' + why);
        assert.deepEqual(group.map(x => x.id), ['tClk', 'tRowsDn', 'tRowsV', 'tRowsUp', 'tRec'], why);
        for (let i = 0; i < group.length; i++) assert.ok(Math.abs(mid(group[i]) - mid(group[0])) <= 2 && (!i || group[i].l >= group[i - 1].r - 0.5), 'one row, in order, no overlap: ' + why);
        assert.ok(group[1].w >= 34 && group[1].h >= 36 && group[4].w >= 46, 'ROWS and REC keep their size: ' + why);
        const gap = group[0].l - Math.max(...nav.map(x => x.r));
        assert.ok(gap >= group[1].w - 0.5, 'a button clear of the tabs: ' + gap + ' ' + why);
        assert.ok(right[0].l - group[4].r <= 6 && group[4].r <= right[0].l && group[0].l > m.width * 0.4, 'the group is against the folder button, at the right: ' + why);
        assert.ok(m.width - right[right.length - 1].r <= 6, 'the CPU meter is still at the edge: ' + why);
        for (const x of nav) assert.ok(x.w >= (wav ? 28 : 25) && x.h >= 37.5, 'tabs still tappable: ' + why);
      }
    } finally { await B.close(); }
  });
}
