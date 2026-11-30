// H6: a Node module-resolve hook for running the repo's UI sweeps (tests/sweep/*.mjs) against the Windows shell's WebView2 instead of a Chrome of their own. Whenever a sweep imports
// tests/sweep/ui-lib.mjs, it gets ui-lib-shell.mjs, which re-exports everything of ui-lib and replaces boot() with a connection to the running shell. No file under tests/sweep is edited.
const SHIM = new URL(process.env.TPD_SWEEP_SHIM === 'wk' ? './wk/ui-lib-wk.mjs' : './ui-lib-shell.mjs', import.meta.url).href;   // H9: TPD_SWEEP_SHIM=wk picks the Mac (WKWebView) driver
export async function resolve(specifier, context, next) {
  const r = await next(specifier, context);
  if (/\/tests\/sweep\/ui-lib\.mjs$/.test(r.url) && !/\/ui-lib-(shell|wk)\.mjs$/.test(context.parentURL || '')) return { ...r, url: SHIM, shortCircuit: true };
  return r;
}
