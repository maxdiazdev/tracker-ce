const { _electron } = require('playwright'); const { execFileSync } = require('child_process');
const items = (pid, m) => { try { return execFileSync('osascript', ['-e', `tell application "System Events" to tell (first process whose unix id is ${pid})
set frontmost to true
get name of menu items of menu 1 of menu bar item "${m}" of menu bar 1
end tell`], { encoding: 'utf8', timeout: 30000 }).trim(); } catch (e) { return 'FAILED ' + String(e.stderr).trim(); } };
(async () => {
  const app = await _electron.launch({ executablePath: process.env.ELECTRON, args: [] });
  await app.firstWindow(); await new Promise((r) => setTimeout(r, 3000));
  const pid = app.process().pid;
  console.log(`::notice title=new::View: ${items(pid, 'View')} | Window: ${items(pid, 'Window')}`);
  await app.evaluate(({ Menu }) => Menu.setApplicationMenu(Menu.buildFromTemplate([{ role: 'appMenu' },
    { label: 'View', submenu: [{ label: 'x' }, { role: 'togglefullscreen' }] }, { role: 'windowMenu' }])));
  await new Promise((r) => setTimeout(r, 1000));
  console.log(`::notice title=old::View: ${items(pid, 'View')} | Window: ${items(pid, 'Window')}`);
  process.exit(0);
})();
