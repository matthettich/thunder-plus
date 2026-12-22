// Wrote tests/fixtures/patch-core-before-862.json: what the cable-graph and edit-op functions of index.html answered BEFORE they were moved onto one shared
// set (build 862), and their source then (for the random comparison in tests/patch-core.test.js). Not run by the tests. It writes today's answers, so run it
// again only after a decided change of a rule, and read the difference: node tests/fixtures/make-patch-core-before-862.js
'use strict';
const fs = require('fs'), path = require('path'), K = require('../helpers/patch-core-cases');
const source = K.source(), want = K.record(K.host(source)), lines = o => Object.entries(o).map(([k, v]) => '  ' + JSON.stringify(k) + ': ' + JSON.stringify(v)).join(',\n');
fs.writeFileSync(path.join(__dirname, 'patch-core-before-862.json'), '{"source": [\n' + source.split('\n').map(l => '  ' + JSON.stringify(l)).join(',\n') + '\n], "want": {"graph": {\n' + lines(want.graph) + '\n}, "ops": {\n' + lines(want.ops) + '\n}}}\n');
