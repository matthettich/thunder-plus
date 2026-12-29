// EVERY SONG ROW PLAYS (web audit S1, 28 Dec). When every track ran into an empty cell and waited, wake() had nobody to follow: a row whose tracks all differ from the row before was never played (the song
// went back to its top, a render ended, a LOOP stopped). Now the song goes on from the row they stopped on. The cases and values of the web's tests/song-row-relay.test.js (makeSeq);
// random songs against the page's own sequencer: ctest `seq_extra`, x-relay-*.
#include "seq_mini.h"
using namespace seqmini;
static Block B(int t, int y, int len = 4, std::vector<Cmd> cmds = {}) { return Block{t, y, {len}, std::move(cmds), false}; }
static Run song_(const std::vector<Block>& b, const SeqOpts& o, int steps) { return play(*song(b), SeqMode::Song, o, steps); }
int main() {
  const SeqOpts LIVE = opts(true), REND = opts(false);
  { const Run p = song_({B(0, 0), B(1, 1)}, LIVE, 24); same(p.note[0], {0, 1, 2}, "live: row 0 on track 0"); same(p.note[1], {0.5, 1.5, 2.5}, "live: row 1 on track 1, then the wrap"); }
  { const Run p = song_({B(0, 0), B(2, 0), B(1, 1), B(0, 2)}, LIVE, 24); same(p.note[0], {0, 1, 1.5, 2.5}, "a relay back: track 0"); same(p.note[2], {0, 1.5}, "a relay back: track 2"); same(p.note[1], {0.5, 2}, "a relay back: track 1"); }
  { const Run p = song_({B(0, 0), B(2, 0), B(1, 1), B(3, 2)}, REND, 200); same(p.note[0], {0}, "render: track 0"); same(p.note[2], {0}, "render: track 2"); same(p.note[1], {0.5}, "render: track 1"); same(p.note[3], {1}, "render: track 3");
    check(!p.alive && p.n == 12, "a render plays every row once and ends after the last (" + std::to_string(p.n) + " steps)"); }
  for (const bool live : {false, true}) { const Run p = song_({B(0, 0), B(1, 1), B(2, 2)}, loop(opts(live), 0, 1), 24);
    check(p.alive, "LOOP goes on"); same(p.note[0], {0, 1, 2}, "LOOP 0-1: track 0"); same(p.note[1], {0.5, 1.5, 2.5}, "LOOP 0-1: track 1"); same(p.note[2], {}, "LOOP 0-1: row 2 is outside"); }
  { const Run p = song_({B(0, 0), B(1, 1)}, loop(opts(true, 1), 1, 1), 12); same(p.note[0], {}, "LOOP 1-1: track 0"); same(p.note[1], {0, 0.5, 1}, "LOOP 1-1: track 1"); }
  { const Run p = song_({B(0, 0), B(1, 2)}, loop(opts(true), 0, 2), 16); same(p.note[0], {0, 1}, "LOOP over a row nobody has: track 0"); same(p.note[1], {0.5, 1.5}, "LOOP over a row nobody has: track 1"); }
  { const Run p = song_({B(0, 0), B(1, 1, 8), B(0, 2)}, LIVE, 20); same(p.note[0], {0, 1.5, 2}, "a row lasts as long as its own blocks: track 0"); same(p.note[1], {0.5}, "a row lasts as long as its own blocks: track 1"); }
  { const std::vector<Block> b = {B(0, 0), B(1, 1), B(2, 3)}; const Run r = song_(b, REND, 200), l = song_(b, LIVE, 20);
    check(r.n == 8, "an entirely empty row ends a render"); same(r.note[2], {}, "render: past the empty row"); same(l.note[0], {0, 1, 2}, "live: back to the section's top"); same(l.note[2], {}, "live: past the empty row"); }
  { const Run p = song_({B(0, 0, 8), B(1, 0), B(1, 1), B(2, 1), B(3, 2)}, REND, 200);   // track 1 plays rows 0 and 1 while track 0 plays row 0
    same(p.note[0], {0}, "ran ahead: track 0"); same(p.note[1], {0, 0.5}, "ran ahead: track 1 does not play row 1 again"); same(p.note[2], {1}, "ran ahead: track 2"); same(p.note[3], {1.5}, "ran ahead: track 3"); }
  { const Run e = song_({B(0, 0), B(1, 1, 4, {{0, END, 0}}), B(2, 2)}, LIVE, 100); check(!e.alive, "END on a relay row ends the song"); same(e.note[2], {}, "nothing after END"); }
  { const Run m = song_({B(0, 0), B(MTC, 1), B(1, 2)}, REND, 100); same(m.note[1], {1}, "the master column alone is a row of its own"); }
  { const std::vector<Block> b = {B(0, 254), B(1, 255)}; check(song_(b, opts(false, 254), 100).n == 8, "the last song row relays to nothing: a render ends"); same(song_(b, opts(true, 254), 16).note[0], {0, 1}, "the last song row: live play wraps"); }
  { SeqOpts o = REND; o.hasOnly = true; o.only = 1ull << 0 | 1ull << 2; const Run p = song_({B(0, 0), B(1, 1), B(2, 1), B(1, 2), B(2, 3)}, o, 100);   // BUS PLAY of tracks 0 and 2: row 2 is empty for them
    same(p.note[2], {0.5}, "only: a row none of the played tracks has ends the section"); same(p.note[1], {}, "only: a track left out does not start"); check(p.n == 8, "only: 8 steps"); }
  return done();
}
