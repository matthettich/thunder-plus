// H9: tells the Mac shell to exit (node quit.mjs [code]); the CI step starts the shell, runs the sweeps, then ends it.
import { Link } from './link.mjs';
await new Link().call('quit', { code: +(process.argv[2] || 0) }, 10000).catch(() => {});
