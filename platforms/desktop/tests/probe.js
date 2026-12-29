const { _electron } = require('playwright'); const { execFileSync } = require('child_process');
const fs = require('fs'), path = require('path'); const dir = path.join(__dirname, '../app'), main = path.join(dir, 'main.js');
const items = (pid, m) => { try { return execFileSync('osascript', ['-e', `tell application "System Events" to tell (first process whose unix id is ${pid})
set frontmost to true
get name of menu items of menu 1 of menu bar item "${m}" of menu bar 1
end tell`], { encoding: 'utf8', timeout: 30000 }).trim(); } catch (e) { return 'FAILED ' + String(e.stderr).trim(); } };
const fixed = fs.readFileSync(main, 'utf8');
async function run(name, source) {
  fs.writeFileSync(main, source);
  const app = await _electron.launch({ executablePath: require(path.join(dir, 'node_modules/electron')), args: [dir] });
  await app.firstWindow(); await new Promise((r) => setTimeout(r, 4000));
  const pid = app.process().pid;
  const first = items(pid, 'View'); await new Promise((r) => setTimeout(r, 1500));
  console.log(`::notice title=${name}::${first} || again: ${items(pid, 'View')}`);
  app.process().kill('SIGKILL'); await new Promise((r) => setTimeout(r, 1500));
}
(async () => {
  const old = fixed.replace(/ *\/\/ no full screen item.*\n/, "{ role: 'togglefullscreen' },\n");
  if (old === fixed) throw new Error('nothing replaced');
  await run('old', old); await run('new', fixed); process.exit(0);
})().catch((e) => { console.log('::error::' + e.message); process.exit(1); });
