// LINT GATE (review P2-8): a narrow set of rules that catch real mistakes (a misspelled name, a duplicated key, dead code
// after return, a missing break), never style. Run with `npm run lint` (tools/lint.mjs lints the pages' inline scripts too).
import globals from 'globals';
const rules = { 'no-undef': 'error', 'no-dupe-keys': 'error', 'no-unreachable': 'error', 'no-fallthrough': 'error', 'no-dupe-else-if': 'error', 'no-self-assign': 'error' };
const pageGlobals = { ...globals.browser,
  tpLog: 'readonly', tpLogs: 'readonly',                     // the first inline script puts these on window (index.html, the logger)
  ThunderMacro: 'readonly', ThunderMacroUI: 'readonly', PsynCore: 'readonly', LxrCore: 'readonly', PumpDrumCore: 'readonly', WavesDSP: 'readonly', FMI: 'readonly',   // classic scripts the page loads before the app (pump synth, lxr, waves)
  S: 'readonly',   // the ENGINE block also runs in the render worker, whose glue declares S; on the page those reads are try-guarded
  PAGE_USE: 'readonly', PAGE_EXAMPLES: 'readonly', TRK_N: 'readonly' };   // waves / chains: optional per-page names, read behind typeof checks
// Audio worklets (tools/lint-files.mjs): only what an AudioWorkletGlobalScope has, plus the names each file looks up behind a guard.
const workletGlobals = { sampleRate: 'readonly', currentTime: 'readonly', currentFrame: 'readonly', registerProcessor: 'readonly',
  AudioWorkletProcessor: 'readonly', globalThis: 'readonly', WebAssembly: 'readonly', console: 'readonly' };
const workletFiles = ['.lint/worklet__*.js', 'master-worklet.js', 'chiplive/chip-live-worklet.js', 'pump/synth/pump-synth-worklet.js', 'chains/chains-worklet.js', 'waves/waves-worklet.js'];
export default [
  { ignores: ['beta/**', 'stable/**', '**/node_modules/**', 'electron/dist/**', 'electron/app/**'] },
  { files: ['.lint/**/*.js', 'thunder-core-client.js'], ignores: ['.lint/worklet__*.js', '.lint/renderWorker__*.js'], languageOptions: { ecmaVersion: 2024, sourceType: 'script', globals: pageGlobals }, rules },
  { files: ['.lint/**/*.mjs'], languageOptions: { ecmaVersion: 2024, sourceType: 'module', globals: pageGlobals }, rules },
  { files: workletFiles, languageOptions: { ecmaVersion: 2024, sourceType: 'script', globals: workletGlobals }, rules },
  { files: ['chiplive/chip-live-worklet.js'], languageOptions: { globals: { module: 'readonly' } } },   // its Node export for the tests, behind typeof
  // the pad render Worker: the ENGINE block plus its glue; importScripts brings the three engines; localStorage is read inside a try (false there)
  { files: ['.lint/renderWorker__*.js'], languageOptions: { ecmaVersion: 2024, sourceType: 'script', globals: { ...globals.worker, WavesDSP: 'readonly', LxrCore: 'readonly', PumpDrumCore: 'readonly', PsynCore: 'readonly',
    localStorage: 'readonly' } }, rules },
  { files: ['electron/preload.js'], languageOptions: { ecmaVersion: 2024, sourceType: 'commonjs', globals: { ...globals.node, ...globals.browser } }, rules },   // runs in the page's renderer
  { files: ['core/patch-macro.js'], languageOptions: { ecmaVersion: 2024, sourceType: 'script', globals: { module: 'readonly', globalThis: 'readonly' } }, rules },   // pure functions, loaded by the three pages and by the tests
  { files: ['chains/macro-ui.js'], languageOptions: { ecmaVersion: 2024, sourceType: 'script', globals: { ...globals.browser, ThunderMacro: 'readonly', module: 'readonly' } }, rules },   // the macro editor both patch editors load
  { files: ['sw.js'], languageOptions: { ecmaVersion: 2024, sourceType: 'script', globals: { ...globals.serviceworker } }, rules },
  { files: ['electron/*.js'], ignores: ['electron/preload.js'], languageOptions: { ecmaVersion: 2024, sourceType: 'commonjs', globals: { ...globals.node } }, rules },
];
