// A test that runs one function in a vm with its own cs = {song:{x, y, top, pg}} (build 867, code-quality plan D2): Arrange's view, arrV, is that same object here, as cs.song.top and .pg are arrV's in the page.
'use strict';
const arrView = c => Object.defineProperty(c, 'arrV', { get: () => c.cs && c.cs.song, configurable: true, enumerable: true });
module.exports = { arrView };
